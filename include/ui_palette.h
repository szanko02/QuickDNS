#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <string_view>
#include <vector>
#include <windows.h>
#include <objbase.h>
#include <propidl.h>
#include <gdiplus.h>

// QuickDNS design tokens
//
// Two switchable Unslop visual styles:
//   1. Graphite    - Matte instrument design (exact, quiet, neutral graphite ramp).
//   2. LiquidGlass - Crafted optical crystal glass (cool smoked obsidian / frosted
//                    crystal neutral ramp, crisp specular top rims, refractive
//                    hairlines, single Signal Cobalt accent, >= 4.5:1 contrast,
//                    zero colorful blobs or glowing halos).

namespace quickdns {

enum class UiStyle {
    Graphite = 0,
    LiquidGlass = 1
};

inline UiStyle ParseUiStyle(std::string_view value) {
    return (value == "liquid_glass") ? UiStyle::LiquidGlass : UiStyle::Graphite;
}

inline const char* UiStyleToString(UiStyle style) {
    return (style == UiStyle::LiquidGlass) ? "liquid_glass" : "graphite";
}

struct ColorPalette {
    // --- Legacy member names (kept for source compatibility) ---------------
    COLORREF bg;               // page background
    COLORREF cardBg;           // card surface
    COLORREF cardBorder;       // hairline on cards, pre-composited for GDI
    COLORREF textPrimary;
    COLORREF textSecondary;
    COLORREF textMuted;        // meta, captions, icons
    COLORREF accentBlue;       // the single chrome accent (ink / focus / selection)
    COLORREF accentGreen;      // semantic: positive / alive / fast
    COLORREF accentAmber;      // semantic: warning / medium latency
    COLORREF accentRed;        // semantic: error / timeout
    COLORREF separator;        // divider hairline, pre-composited for GDI
    COLORREF btnPrimaryBg;
    COLORREF btnPrimaryHover;
    COLORREF btnPrimaryPress;
    COLORREF btnPrimaryBorder;
    COLORREF btnPrimaryText;
    COLORREF btnBenchBg;       // mapped to the neutral secondary button (no second accent)
    COLORREF btnBenchHover;
    COLORREF btnBenchPress;
    COLORREF btnBenchBorder;
    COLORREF btnBenchText;
    COLORREF btnUtilBg;        // neutral secondary button = raised surface
    COLORREF btnUtilHover;
    COLORREF btnUtilPress;
    COLORREF btnUtilBorder;
    COLORREF btnUtilText;
    COLORREF graphBg;          // recessed chart well
    COLORREF graphBorder;
    COLORREF graphGrid;
    COLORREF graphLine;
    COLORREF graphText;

    // --- New tokens ---------------------------------------------------------
    COLORREF bgDeep;           // deepest surface (wells, sidebars)
    COLORREF surfaceRaised;    // inputs, active rows, secondary buttons
    COLORREF surfaceHover;     // hover step above surfaceRaised
    COLORREF surfacePress;     // pressed step
    COLORREF hairline;         // generic hairline, pre-composited over cardBg
    COLORREF focusRing;        // keyboard focus ring (accent)
    COLORREF accentText;       // accent used as text / ink on cardBg (>= 4.5:1)
    COLORREF textDisabled;     // disabled labels
};

inline ColorPalette GetPalette(bool isDark, UiStyle style = UiStyle::Graphite) {
    ColorPalette p{};
    if (style == UiStyle::LiquidGlass) {
        if (isDark) {
            // Smoked obsidian optical glass ramp (cool-neutral, zero neon/purple)
            p.bgDeep        = RGB(8, 12, 18);       // #080C12 recessed chart/well
            p.bg            = RGB(11, 15, 23);      // #0B0F17 canvas base
            p.cardBg        = RGB(19, 25, 36);      // #131924 frosted dark glass pane (harmonizes with WM_CTLCOLOREDIT)
            p.surfaceRaised = RGB(26, 34, 48);      // #1A2230 elevated frosted pane / inputs / secondary controls
            p.surfaceHover  = RGB(34, 44, 62);      // #222C3E smooth brightness lift
            p.surfacePress  = RGB(21, 28, 40);      // #151C28 tactile press step

            // Refractive cool-white hairlines pre-composited for GDI
            p.cardBorder = RGB(44, 56, 74);         // #2C384A
            p.separator  = RGB(34, 43, 58);         // #222B3A
            p.hairline   = RGB(44, 56, 74);         // #2C384A

            // Text roles (all >= 4.5:1 on bg, cardBg, and surfaceRaised)
            p.textPrimary   = RGB(240, 244, 250);   // #F0F4FA (~14.5:1 on surfaceRaised)
            p.textSecondary = RGB(168, 179, 196);   // #A8B3C4 (~7.5:1 on surfaceRaised)
            p.textMuted     = RGB(134, 147, 166);   // #8693A6 (~5.0:1 on surfaceRaised)
            p.textDisabled  = RGB(88, 100, 118);    // #586476

            // Single accent: crisp Signal Cobalt / Ice-Blue (>= 6.2:1 on dark panes)
            p.accentBlue = RGB(96, 165, 250);       // #60A5FA
            p.accentText = RGB(96, 165, 250);       // #60A5FA
            p.focusRing  = RGB(96, 165, 250);       // #60A5FA

            // Semantic, calibrated for dark obsidian glass (>= 4.5:1 on surfaceRaised)
            p.accentGreen = RGB(74, 204, 146);      // #4ACC92
            p.accentAmber = RGB(238, 178, 66);      // #EEB242
            p.accentRed   = RGB(244, 100, 107);     // #F4646B

            // Primary button: Signal Cobalt glass lens (white text >= 5.0:1 on all states)
            p.btnPrimaryBg     = RGB(29, 95, 214);  // #1D5FD6 (~5.77:1 with white)
            p.btnPrimaryHover  = RGB(36, 106, 228); // #246AE4 (~5.05:1 with white)
            p.btnPrimaryPress  = RGB(22, 76, 178);  // #164CB2 (~7.7:1 with white)
            p.btnPrimaryBorder = RGB(96, 165, 250); // #60A5FA crisp specular rim
            p.btnPrimaryText   = RGB(255, 255, 255);

            // Secondary / utility frosted glass controls
            p.btnUtilBg     = p.surfaceRaised;
            p.btnUtilHover  = p.surfaceHover;
            p.btnUtilPress  = p.surfacePress;
            p.btnUtilBorder = RGB(58, 72, 94);      // #3A485E
            p.btnUtilText   = p.textPrimary;

            p.btnBenchBg     = p.btnUtilBg;
            p.btnBenchHover  = p.btnUtilHover;
            p.btnBenchPress  = p.btnUtilPress;
            p.btnBenchBorder = p.btnUtilBorder;
            p.btnBenchText   = p.btnUtilText;

            // Charts
            p.graphBg     = p.bgDeep;
            p.graphBorder = p.cardBorder;
            p.graphGrid   = RGB(36, 47, 64);
            p.graphLine   = p.accentBlue;
            p.graphText   = p.textMuted;
        } else {
            // Airy frosted crystal ramp (cool-neutral, luminous panes)
            p.bgDeep        = RGB(224, 232, 242);   // #E0E8F2 recessed crystal well
            p.bg            = RGB(235, 240, 247);   // #EBF0F7 canvas base
            p.cardBg        = RGB(248, 250, 253);   // #F8FAFD luminous white-frosted glass pane
            p.surfaceRaised = RGB(240, 244, 250);   // #F0F4FA raised frosted input / surface
            p.surfaceHover  = RGB(231, 237, 246);   // #E7EDF6 smooth hover step
            p.surfacePress  = RGB(219, 228, 240);   // #DBE4F0 tactile press step

            // Refractive cool-slate hairlines pre-composited for GDI
            p.cardBorder = RGB(203, 214, 229);      // #CBD6E5
            p.separator  = RGB(213, 222, 235);      // #D5DEEB
            p.hairline   = RGB(203, 214, 229);      // #CBD6E5

            // Text roles (all >= 4.5:1 on bg, cardBg, and surfaceRaised)
            p.textPrimary   = RGB(15, 23, 36);      // #0F1724 (~15.8:1 on bg)
            p.textSecondary = RGB(62, 74, 92);      // #3E4A5C (~7.8:1 on bg)
            p.textMuted     = RGB(90, 103, 122);    // #5A677A (~4.98:1 on bg)
            p.textDisabled  = RGB(142, 154, 171);   // #8E9AAB

            // Single accent: Deep Cobalt (#1D5FD6, >= 5.0:1 on bg and >= 5.5:1 on cardBg)
            p.accentBlue = RGB(29, 95, 214);        // #1D5FD6
            p.accentText = RGB(29, 95, 214);        // #1D5FD6
            p.focusRing  = RGB(29, 95, 214);        // #1D5FD6

            // Semantic (all >= 5.0:1 on bg and cardBg)
            p.accentGreen = RGB(16, 114, 58);       // #10723A
            p.accentAmber = RGB(168, 78, 8);        // #A84E08
            p.accentRed   = RGB(204, 34, 42);       // #CC222A

            // Primary button: Deep Cobalt glass lens (white text >= 5.7:1 on all states)
            p.btnPrimaryBg     = RGB(29, 95, 214);  // #1D5FD6
            p.btnPrimaryHover  = RGB(24, 81, 188);  // #1851BC
            p.btnPrimaryPress  = RGB(19, 66, 156);  // #13429C
            p.btnPrimaryBorder = RGB(24, 81, 188);
            p.btnPrimaryText   = RGB(255, 255, 255);

            // Secondary / utility frosted crystal controls
            p.btnUtilBg     = RGB(245, 248, 252);   // #F5F8FC
            p.btnUtilHover  = RGB(236, 242, 250);   // #ECF2FA
            p.btnUtilPress  = RGB(224, 232, 243);   // #E0E8F3
            p.btnUtilBorder = RGB(196, 209, 226);   // #C4D1E2
            p.btnUtilText   = p.textPrimary;

            p.btnBenchBg     = p.btnUtilBg;
            p.btnBenchHover  = p.btnUtilHover;
            p.btnBenchPress  = p.btnUtilPress;
            p.btnBenchBorder = p.btnUtilBorder;
            p.btnBenchText   = p.btnUtilText;

            // Charts
            p.graphBg     = RGB(242, 246, 251);     // #F2F6FB
            p.graphBorder = p.cardBorder;
            p.graphGrid   = RGB(214, 223, 235);
            p.graphLine   = p.accentBlue;
            p.graphText   = p.textMuted;
        }
        return p;
    }

    if (isDark) {
        // Neutral graphite ramp
        p.bgDeep        = RGB(15, 16, 18);
        p.bg            = RGB(20, 21, 23);
        p.cardBg        = RGB(26, 27, 30);
        p.surfaceRaised = RGB(35, 36, 40);
        p.surfaceHover  = RGB(43, 45, 49);
        p.surfacePress  = RGB(30, 31, 35);

        // Hairlines (primary text at ~8% over the surface)
        p.cardBorder = RGB(42, 43, 47);
        p.separator  = RGB(37, 38, 42);
        p.hairline   = RGB(42, 43, 47);

        // Text roles
        p.textPrimary   = RGB(237, 237, 239);
        p.textSecondary = RGB(161, 163, 170);
        p.textMuted     = RGB(133, 135, 141);
        p.textDisabled  = RGB(92, 94, 100);

        // Single accent: signal cobalt
        p.accentBlue = RGB(91, 156, 245);
        p.accentText = RGB(91, 156, 245);
        p.focusRing  = RGB(91, 156, 245);

        // Semantic, toned to sit inside the ramp
        p.accentGreen = RGB(76, 195, 138);
        p.accentAmber = RGB(229, 169, 59);
        p.accentRed   = RGB(229, 72, 77);

        // Primary button (white text >= 4.5:1 on all states)
        p.btnPrimaryBg     = RGB(29, 99, 220);
        p.btnPrimaryHover  = RGB(36, 108, 232);
        p.btnPrimaryPress  = RGB(24, 82, 184);
        p.btnPrimaryBorder = RGB(36, 108, 232);
        p.btnPrimaryText   = RGB(255, 255, 255);

        // Secondary buttons: raised neutral surface + hairline
        p.btnUtilBg     = p.surfaceRaised;
        p.btnUtilHover  = p.surfaceHover;
        p.btnUtilPress  = p.surfacePress;
        p.btnUtilBorder = RGB(50, 52, 58);
        p.btnUtilText   = p.textPrimary;

        // Former "bench" tier collapses into the neutral secondary button
        p.btnBenchBg     = p.btnUtilBg;
        p.btnBenchHover  = p.btnUtilHover;
        p.btnBenchPress  = p.btnUtilPress;
        p.btnBenchBorder = p.btnUtilBorder;
        p.btnBenchText   = p.btnUtilText;

        // Charts
        p.graphBg     = p.bgDeep;
        p.graphBorder = p.separator;
        p.graphGrid   = RGB(44, 46, 51);
        p.graphLine   = p.accentBlue;
        p.graphText   = p.textMuted;
    } else {
        // Neutral graphite ramp
        p.bgDeep        = RGB(243, 244, 246);
        p.bg            = RGB(250, 250, 251);
        p.cardBg        = RGB(255, 255, 255);
        p.surfaceRaised = RGB(243, 244, 246);
        p.surfaceHover  = RGB(234, 236, 239);
        p.surfacePress  = RGB(225, 228, 232);

        // Hairlines
        p.cardBorder = RGB(230, 231, 234);
        p.separator  = RGB(234, 236, 239);
        p.hairline   = RGB(230, 231, 234);

        // Text roles
        p.textPrimary   = RGB(23, 24, 26);
        p.textSecondary = RGB(82, 84, 91);
        p.textMuted     = RGB(110, 113, 122);
        p.textDisabled  = RGB(160, 163, 170);

        // Single accent: signal cobalt
        p.accentBlue = RGB(29, 95, 214);
        p.accentText = RGB(29, 95, 214);
        p.focusRing  = RGB(29, 95, 214);

        // Semantic
        p.accentGreen = RGB(21, 128, 61);
        p.accentAmber = RGB(180, 83, 9);
        p.accentRed   = RGB(220, 38, 38);

        // Primary button
        p.btnPrimaryBg     = RGB(29, 95, 214);
        p.btnPrimaryHover  = RGB(24, 80, 184);
        p.btnPrimaryPress  = RGB(20, 66, 153);
        p.btnPrimaryBorder = RGB(24, 80, 184);
        p.btnPrimaryText   = RGB(255, 255, 255);

        // Secondary buttons
        p.btnUtilBg     = p.surfaceRaised;
        p.btnUtilHover  = p.surfaceHover;
        p.btnUtilPress  = p.surfacePress;
        p.btnUtilBorder = RGB(220, 223, 228);
        p.btnUtilText   = p.textPrimary;

        p.btnBenchBg     = p.btnUtilBg;
        p.btnBenchHover  = p.btnUtilHover;
        p.btnBenchPress  = p.btnUtilPress;
        p.btnBenchBorder = p.btnUtilBorder;
        p.btnBenchText   = p.btnUtilText;

        // Charts
        p.graphBg     = p.bg;
        p.graphBorder = p.cardBorder;
        p.graphGrid   = RGB(228, 230, 234);
        p.graphLine   = p.accentBlue;
        p.graphText   = p.textMuted;
    }
    return p;
}

// --- Metrics: 4px grid, control heights, nested radii, type scale ----------
// All values are in 96-DPI pixels; scale them with the window DPI.
struct UiMetrics {
    // Spacing scale
    static constexpr int SPACE_4  = 4;
    static constexpr int SPACE_8  = 8;
    static constexpr int SPACE_12 = 12;
    static constexpr int SPACE_16 = 16;
    static constexpr int SPACE_20 = 20;
    static constexpr int SPACE_24 = 24;
    static constexpr int SPACE_32 = 32;

    // Layout roles
    static constexpr int MARGIN_MAIN   = 20;  // main window page edge
    static constexpr int MARGIN_DIALOG = 24;  // dialog page edge
    static constexpr int CARD_PAD      = 16;
    static constexpr int GROUP_GAP     = 16;  // between groups
    static constexpr int ITEM_GAP      = 8;   // between related items
    static constexpr int LABEL_GAP     = 4;   // label to its control

    // Control heights
    static constexpr int ROW_COMPACT   = 32;  // compact buttons, list items, read-only fields
    static constexpr int ROW_DEFAULT   = 36;  // inputs, combos, secondary buttons
    static constexpr int BTN_PRIMARY_H = 40;  // primary action
    static constexpr int LABEL_H       = 16;  // 12px caption line
    static constexpr int BODY_LINE_H   = 20;  // 14px body line

    // Scrollbars
    static constexpr int SCROLL_THUMB   = 6;
    static constexpr int SCROLL_RESERVE = 16;

    // Radii (nested: inner = max(4, outer - padding))
    static constexpr float RADIUS_PANEL   = 16.0f;
    static constexpr float RADIUS_CARD    = 12.0f;
    static constexpr float RADIUS_CONTROL = 8.0f;
    static constexpr float RADIUS_TAG     = 4.0f;
    static constexpr float RADIUS_SCROLL  = 3.0f;

    // Strokes
    static constexpr float HAIRLINE_PX   = 1.0f;
    static constexpr float FOCUS_RING_PX = 1.5f;
    static constexpr float ICON_STROKE   = 1.5f;
    static constexpr int   ICON_SIZE     = 16;
    static constexpr int   STATUS_DOT    = 6;   // signature node dot diameter

    // Type scale (px)
    static constexpr int FONT_TITLE = 18;
    static constexpr int FONT_BODY  = 14;
    static constexpr int FONT_MONO  = 13;
    static constexpr int FONT_SMALL = 12;

    // Motion
    static constexpr int ANIM_TICK_MS  = 16;
    static constexpr int HOVER_MS      = 140;
};

constexpr float NestedRadius(float outer, float padding) {
    return (outer - padding) < 4.0f ? 4.0f : (outer - padding);
}

// Style-aware radii (in 96-DPI pixels; multiply by dpiScale when drawing)
constexpr float PanelRadius(UiStyle style) {
    return (style == UiStyle::LiquidGlass) ? 20.0f : UiMetrics::RADIUS_PANEL;
}

constexpr float CardRadius(UiStyle style) {
    return (style == UiStyle::LiquidGlass) ? 16.0f : UiMetrics::RADIUS_CARD;
}

constexpr float ControlRadius(UiStyle style) {
    return (style == UiStyle::LiquidGlass) ? 10.0f : UiMetrics::RADIUS_CONTROL;
}

constexpr float TagRadius(UiStyle style) {
    return (style == UiStyle::LiquidGlass) ? 6.0f : UiMetrics::RADIUS_TAG;
}

// --- Color helpers ----------------------------------------------------------
constexpr BYTE HAIRLINE_ALPHA = 20;   // ~8% of 255

inline Gdiplus::Color ToGdip(COLORREF c, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}

// Hairline as translucent primary text (GDI+ drawing over any surface)
inline Gdiplus::Color HairlineGdipColor(const ColorPalette& pal, BYTE alpha = HAIRLINE_ALPHA) {
    return ToGdip(pal.textPrimary, alpha);
}

inline COLORREF LerpColor(COLORREF c1, COLORREF c2, float t) {
    if (t <= 0.0f) return c1;
    if (t >= 1.0f) return c2;
    int r = static_cast<int>(GetRValue(c1) + (GetRValue(c2) - GetRValue(c1)) * t);
    int g = static_cast<int>(GetGValue(c1) + (GetGValue(c2) - GetGValue(c1)) * t);
    int b = static_cast<int>(GetBValue(c1) + (GetBValue(c2) - GetBValue(c1)) * t);
    return RGB((std::clamp)(r, 0, 255), (std::clamp)(g, 0, 255), (std::clamp)(b, 0, 255));
}

// Pre-composite fg at `alpha` (0..1) over bg, for plain GDI drawing
inline COLORREF BlendOver(COLORREF fg, COLORREF bg, float alpha) {
    return LerpColor(bg, fg, alpha);
}

// Hairline pre-composited over a given surface, for plain GDI drawing
inline COLORREF HairlineOver(const ColorPalette& pal, COLORREF surface, float alpha = 0.08f) {
    return BlendOver(pal.textPrimary, surface, alpha);
}

// Ease-out step for timer-driven hover tweens (cubic-bezier(0.22,1,0.36,1) approximation)
inline float EaseOutStep(float current, float target, float factor = 0.28f) {
    float diff = target - current;
    if (diff > -0.02f && diff < 0.02f) return target;
    return current + diff * factor;
}

// --- Geometry helpers -------------------------------------------------------
inline void AddRoundedRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius) {
    if (rect.Width <= 0.0f || rect.Height <= 0.0f) {
        return;
    }
    if (radius <= 0.0f) {
        path.AddRectangle(rect);
        return;
    }
    float diameter = (std::min)({radius * 2.0f, rect.Width, rect.Height});
    path.AddArc(rect.X, rect.Y, diameter, diameter, 180.0f, 90.0f);
    path.AddArc(rect.GetRight() - diameter, rect.Y, diameter, diameter, 270.0f, 90.0f);
    path.AddArc(rect.GetRight() - diameter, rect.GetBottom() - diameter, diameter, diameter, 0.0f, 90.0f);
    path.AddArc(rect.X, rect.GetBottom() - diameter, diameter, diameter, 90.0f, 90.0f);
    path.CloseFigure();
}

// Keyboard focus ring drawn just inside `rect` (GDI+), radius matches the control
inline void DrawFocusRing(Gdiplus::Graphics& g, const ColorPalette& pal,
                          const Gdiplus::RectF& rect, float radius, float dpiScale) {
    float inset = 1.0f * dpiScale;
    Gdiplus::RectF r(rect.X + inset, rect.Y + inset,
                     rect.Width - 2.0f * inset, rect.Height - 2.0f * inset);
    if (r.Width <= 0.0f || r.Height <= 0.0f) return;
    Gdiplus::GraphicsPath path;
    AddRoundedRect(path, r, (std::max)(2.0f, radius - inset));
    Gdiplus::Pen pen(ToGdip(pal.focusRing), UiMetrics::FOCUS_RING_PX * dpiScale);
    g.DrawPath(&pen, &path);
}

// --- Shared Graphite / LiquidGlass Rendering Helpers ------------------------

// Applies DWM immersive dark mode, rounded corners (Win11+), and system backdrop
// type (Win11 22621+): DWMSBT_MAINWINDOW (Mica) for LiquidGlass, DWMSBT_NONE for
// Graphite. Uses dynamic lookup in dwmapi.dll and ignores unsupported OS errors.
inline void ApplyWindowStyleBackdrop(HWND hwnd, bool isDark, UiStyle style) {
    if (!hwnd || !IsWindow(hwnd)) return;

    using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static DwmSetWindowAttributeFn pfnDwmSetAttr = []() -> DwmSetWindowAttributeFn {
        HMODULE hDwm = GetModuleHandleW(L"dwmapi.dll");
        if (!hDwm) {
            hDwm = LoadLibraryW(L"dwmapi.dll");
        }
        if (!hDwm) return nullptr;
        return reinterpret_cast<DwmSetWindowAttributeFn>(
            reinterpret_cast<void*>(GetProcAddress(hDwm, "DwmSetWindowAttribute")));
    }();
    if (!pfnDwmSetAttr) return;

    const BOOL useDark = isDark ? TRUE : FALSE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE (20 on Win10 20H1+/Win11, 19 on Win10 1903/1909)
    if (FAILED(pfnDwmSetAttr(hwnd, 20u, &useDark, sizeof(useDark)))) {
        (void)pfnDwmSetAttr(hwnd, 19u, &useDark, sizeof(useDark));
    }

    // DWMWA_WINDOW_CORNER_PREFERENCE (33) = DWMWCP_ROUND (2)
    const DWORD cornerPref = 2u;
    (void)pfnDwmSetAttr(hwnd, 33u, &cornerPref, sizeof(cornerPref));

    // DWMWA_SYSTEMBACKDROP_TYPE (38, Win11 22621+):
    // DWMSBT_NONE (1) for Graphite; DWMSBT_MAINWINDOW (2, Mica) for LiquidGlass.
    const DWORD backdropType = (style == UiStyle::LiquidGlass) ? 2u : 1u;
    (void)pfnDwmSetAttr(hwnd, 38u, &backdropType, sizeof(backdropType));
}

// Samples the ambient window canvas color at normalized vertical position [0..1],
// useful for matching child-control rounded corners over PaintWindowCanvas.
inline COLORREF SampleCanvasColor(float normY, const ColorPalette& pal, bool isDark, UiStyle style) {
    if (style != UiStyle::LiquidGlass) {
        return pal.bg;
    }
    const float t = (std::clamp)(normY, 0.0f, 1.0f);
    if (isDark) {
        return LerpColor(RGB(15, 21, 32), RGB(9, 13, 20), t);
    }
    return LerpColor(RGB(244, 248, 253), RGB(228, 235, 244), t);
}

// Paints the window client canvas: flat pal.bg for Graphite; subtle vertical
// monochrome-ice ambient gradient + faint top optical sheen for LiquidGlass
// (strictly one cool-neutral ramp, zero colorful blobs).
inline void PaintWindowCanvas(Gdiplus::Graphics& g, const RECT& rc,
                              const ColorPalette& pal, bool isDark, UiStyle style) {
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    const Gdiplus::RectF canvasRect(static_cast<float>(rc.left), static_cast<float>(rc.top), w, h);

    if (style != UiStyle::LiquidGlass) {
        Gdiplus::SolidBrush bgBrush(ToGdip(pal.bg));
        g.FillRectangle(&bgBrush, canvasRect);
        return;
    }

    const Gdiplus::Color topCol = isDark ? Gdiplus::Color(255, 15, 21, 32)
                                         : Gdiplus::Color(255, 244, 248, 253);
    const Gdiplus::Color botCol = isDark ? Gdiplus::Color(255, 9, 13, 20)
                                         : Gdiplus::Color(255, 228, 235, 244);

    Gdiplus::LinearGradientBrush gradBrush(
        Gdiplus::PointF(canvasRect.X, canvasRect.Y),
        Gdiplus::PointF(canvasRect.X, canvasRect.GetBottom()),
        topCol, botCol);
    gradBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    g.FillRectangle(&gradBrush, canvasRect);

    // Faint top optical sheen within the neutral white/ice ramp
    const float sheenH = (std::clamp)(h * 0.16f, 20.0f, 88.0f);
    if (sheenH >= 2.0f) {
        const Gdiplus::RectF sheenRect(canvasRect.X, canvasRect.Y, w, sheenH);
        Gdiplus::LinearGradientBrush sheenBrush(
            Gdiplus::PointF(sheenRect.X, sheenRect.Y),
            Gdiplus::PointF(sheenRect.X, sheenRect.GetBottom()),
            Gdiplus::Color(isDark ? 16 : 92, 255, 255, 255),
            Gdiplus::Color(0, 255, 255, 255));
        sheenBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        g.FillRectangle(&sheenBrush, sheenRect);
    }

    // Subtle 1px top optical edge catch-light
    Gdiplus::Pen topEdgePen(Gdiplus::Color(isDark ? 22 : 155, 255, 255, 255), 1.0f);
    g.DrawLine(&topEdgePen, canvasRect.X, canvasRect.Y + 0.5f, canvasRect.GetRight(), canvasRect.Y + 0.5f);
}

// Draws a rounded surface card / pane for Graphite or LiquidGlass.
// `radius` is expected already DPI-scaled (e.g. CardRadius(style) * dpiScale).
inline void DrawSurfaceCard(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, float radius,
                            const ColorPalette& pal, bool isDark, UiStyle style,
                            bool elevated = false, float dpiScale = 1.0f) {
    if (rect.Width <= 1.0f || rect.Height <= 1.0f) return;
    const float scale = (dpiScale > 0.1f) ? dpiScale : 1.0f;

    Gdiplus::GraphicsPath cardPath;
    AddRoundedRect(cardPath, rect, radius);

    if (style != UiStyle::LiquidGlass) {
        Gdiplus::SolidBrush fillBrush(ToGdip(elevated ? pal.surfaceRaised : pal.cardBg));
        g.FillPath(&fillBrush, &cardPath);
        Gdiplus::Pen borderPen(HairlineGdipColor(pal), UiMetrics::HAIRLINE_PX * scale);
        g.DrawPath(&borderPen, &cardPath);
        return;
    }

    // Light theme only: tight, soft neutral drop shadow (zero shadow on dark theme)
    if (!isDark) {
        const Gdiplus::RectF shOuter(rect.X, rect.Y + 2.0f * scale, rect.Width, rect.Height);
        Gdiplus::GraphicsPath shOuterPath;
        AddRoundedRect(shOuterPath, shOuter, radius);
        Gdiplus::SolidBrush shOuterBrush(Gdiplus::Color(elevated ? 14 : 10, 15, 23, 36));
        g.FillPath(&shOuterBrush, &shOuterPath);

        const Gdiplus::RectF shInner(rect.X, rect.Y + 1.0f * scale, rect.Width, rect.Height);
        Gdiplus::GraphicsPath shInnerPath;
        AddRoundedRect(shInnerPath, shInner, radius);
        Gdiplus::SolidBrush shInnerBrush(Gdiplus::Color(elevated ? 20 : 14, 15, 23, 36));
        g.FillPath(&shInnerBrush, &shInnerPath);
    }

    // Translucent frosted vertical glass fill (centered on pal.cardBg / pal.surfaceRaised
    // so opaque Win32 EDIT/STATIC children harmonize without seams)
    Gdiplus::Color fillTop;
    Gdiplus::Color fillBot;
    if (isDark) {
        fillTop = elevated ? Gdiplus::Color(244, 33, 43, 60) : Gdiplus::Color(240, 24, 32, 46);
        fillBot = elevated ? Gdiplus::Color(238, 22, 29, 42) : Gdiplus::Color(236, 16, 22, 32);
    } else {
        fillTop = elevated ? Gdiplus::Color(250, 255, 255, 255) : Gdiplus::Color(246, 252, 254, 255);
        fillBot = elevated ? Gdiplus::Color(242, 241, 246, 252) : Gdiplus::Color(238, 242, 247, 253);
    }

    Gdiplus::LinearGradientBrush fillBrush(
        Gdiplus::PointF(rect.X, rect.Y),
        Gdiplus::PointF(rect.X, rect.GetBottom()),
        fillTop, fillBot);
    fillBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    g.FillPath(&fillBrush, &cardPath);

    // Inner top specular sheen + curved top-rim refraction clipped to the card
    {
        Gdiplus::GraphicsState st = g.Save();
        g.SetClip(&cardPath, Gdiplus::CombineModeIntersect);

        const float sheenH = (std::min)(rect.Height * 0.28f, 24.0f * scale);
        if (sheenH >= 2.0f) {
            Gdiplus::LinearGradientBrush sheenBrush(
                Gdiplus::PointF(rect.X, rect.Y),
                Gdiplus::PointF(rect.X, rect.Y + sheenH),
                Gdiplus::Color(isDark ? (elevated ? 18 : 13) : (elevated ? 52 : 42), 255, 255, 255),
                Gdiplus::Color(0, 255, 255, 255));
            sheenBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
            g.FillRectangle(&sheenBrush, rect.X, rect.Y, rect.Width, sheenH);
        }

        const float inset = 0.75f * scale;
        const Gdiplus::RectF innerRect(
            rect.X + inset, rect.Y + inset,
            rect.Width - 2.0f * inset, rect.Height - 2.0f * inset);
        if (innerRect.Width > 2.0f && innerRect.Height > 2.0f) {
            const float rimH = (std::min)(rect.Height * 0.45f, (std::max)(radius, 4.0f * scale) + 3.0f * scale);
            g.SetClip(Gdiplus::RectF(rect.X, rect.Y, rect.Width, rimH), Gdiplus::CombineModeIntersect);

            Gdiplus::GraphicsPath innerPath;
            AddRoundedRect(innerPath, innerRect, (std::max)(2.0f, radius - inset));

            Gdiplus::LinearGradientBrush specBrush(
                Gdiplus::PointF(innerRect.X, innerRect.Y),
                Gdiplus::PointF(innerRect.X, innerRect.Y + rimH),
                Gdiplus::Color(isDark ? (elevated ? 64 : 54) : (elevated ? 225 : 210), 255, 255, 255),
                Gdiplus::Color(0, 255, 255, 255));
            specBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
            Gdiplus::Pen specPen(&specBrush, UiMetrics::HAIRLINE_PX * scale);
            g.DrawPath(&specPen, &innerPath);
        }

        g.Restore(st);
    }

    // Crisp refractive outer hairline border
    const Gdiplus::Color rimTop = isDark ? Gdiplus::Color(elevated ? 68 : 54, 226, 238, 255)
                                         : Gdiplus::Color(215, 255, 255, 255);
    const Gdiplus::Color rimBot = isDark ? Gdiplus::Color(24, 156, 180, 214)
                                         : Gdiplus::Color(152, 176, 193, 216);
    Gdiplus::LinearGradientBrush rimBrush(
        Gdiplus::PointF(rect.X, rect.Y),
        Gdiplus::PointF(rect.X, rect.GetBottom()),
        rimTop, rimBot);
    rimBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    Gdiplus::Pen rimPen(&rimBrush, UiMetrics::HAIRLINE_PX * scale);
    g.DrawPath(&rimPen, &cardPath);
}

// Draws a rounded button / chip control surface for Graphite or LiquidGlass.
// `radius` is expected already DPI-scaled (e.g. ControlRadius(style) * dpiScale).
// `hoverT` in [0..1] drives smooth hover transitions (pass < 0 to derive from `isHovered`).
inline void DrawControlSurface(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, float radius,
                               const ColorPalette& pal, bool isDark, UiStyle style,
                               bool isPrimary, bool isHovered, bool isPressed, bool isDisabled,
                               float hoverT = -1.0f, float dpiScale = 1.0f) {
    if (rect.Width <= 1.0f || rect.Height <= 1.0f) return;
    const float scale = (dpiScale > 0.1f) ? dpiScale : 1.0f;
    const float t = isDisabled
        ? 0.0f
        : (hoverT < 0.0f ? (isHovered ? 1.0f : 0.0f) : (std::clamp)(hoverT, 0.0f, 1.0f));

    Gdiplus::GraphicsPath path;
    AddRoundedRect(path, rect, radius);

    if (style != UiStyle::LiquidGlass) {
        COLORREF fillCol;
        Gdiplus::Color borderCol;
        if (isDisabled) {
            fillCol = isPrimary ? pal.surfaceRaised : pal.cardBg;
            borderCol = HairlineGdipColor(pal, 14);
        } else if (isPrimary) {
            fillCol = isPressed ? pal.btnPrimaryPress
                                : LerpColor(pal.btnPrimaryBg, pal.btnPrimaryHover, t);
            borderCol = ToGdip(isPressed ? pal.btnPrimaryPress
                                         : LerpColor(pal.btnPrimaryBorder, pal.btnPrimaryHover, t));
        } else {
            fillCol = isPressed ? pal.btnUtilPress
                                : LerpColor(pal.btnUtilBg, pal.btnUtilHover, t);
            borderCol = ToGdip(LerpColor(pal.btnUtilBorder, pal.textMuted, t * 0.16f));
        }

        Gdiplus::SolidBrush fillBrush(ToGdip(fillCol));
        g.FillPath(&fillBrush, &path);

        if (isDark && !isDisabled && !isPressed) {
            Gdiplus::GraphicsState st = g.Save();
            g.SetClip(&path, Gdiplus::CombineModeIntersect);
            Gdiplus::Pen topHi(Gdiplus::Color(isPrimary ? 34 : 24, 255, 255, 255),
                               UiMetrics::HAIRLINE_PX * scale);
            g.DrawLine(&topHi, rect.X + 0.5f, rect.Y + 0.5f, rect.GetRight() - 0.5f, rect.Y + 0.5f);
            g.Restore(st);
        }

        Gdiplus::Pen borderPen(borderCol, UiMetrics::HAIRLINE_PX * scale);
        g.DrawPath(&borderPen, &path);
        return;
    }

    // --- LiquidGlass control surface ----------------------------------------
    if (isDisabled) {
        Gdiplus::SolidBrush disBrush(isDark ? Gdiplus::Color(168, 20, 27, 39)
                                            : Gdiplus::Color(180, 232, 238, 246));
        g.FillPath(&disBrush, &path);
        Gdiplus::Pen disPen(isDark ? Gdiplus::Color(26, 220, 234, 252)
                                   : Gdiplus::Color(96, 174, 190, 212),
                            UiMetrics::HAIRLINE_PX * scale);
        g.DrawPath(&disPen, &path);
        return;
    }

    // Tight neutral shadow on Light theme when resting/hovered (zero glow)
    if (!isDark && !isPressed) {
        const Gdiplus::RectF shRect(rect.X, rect.Y + 1.0f * scale, rect.Width, rect.Height);
        Gdiplus::GraphicsPath shPath;
        AddRoundedRect(shPath, shRect, radius);
        Gdiplus::SolidBrush shBrush(Gdiplus::Color(isPrimary ? 24 : 14, 15, 23, 36));
        g.FillPath(&shBrush, &shPath);
    }

    Gdiplus::Color fillTop;
    Gdiplus::Color fillBot;
    Gdiplus::Color rimTop;
    Gdiplus::Color rimBot;
    BYTE specAlpha = 0;

    if (isPrimary) {
        const COLORREF base = isPressed
            ? pal.btnPrimaryPress
            : LerpColor(pal.btnPrimaryBg, pal.btnPrimaryHover, t);
        // Subtle monochrome-light lens modeling inside Signal Cobalt (>= 4.5:1 white contrast)
        const COLORREF topRgb = LerpColor(base, RGB(255, 255, 255),
                                          isPressed ? 0.02f : (0.05f + 0.03f * t));
        const COLORREF botRgb = LerpColor(base, RGB(8, 26, 70),
                                          isPressed ? 0.14f : 0.09f);
        fillTop = ToGdip(topRgb, 252);
        fillBot = ToGdip(botRgb, 252);

        const int rimA = isPressed ? 78 : static_cast<int>(126.0f + 34.0f * t);
        rimTop = Gdiplus::Color(static_cast<BYTE>(rimA), 196, 224, 255);
        rimBot = Gdiplus::Color(110, 18, 58, 138);
        specAlpha = isPressed ? 34 : static_cast<BYTE>(68.0f + 26.0f * t);
    } else {
        const COLORREF base = isPressed
            ? pal.btnUtilPress
            : LerpColor(pal.btnUtilBg, pal.btnUtilHover, t);
        if (isDark) {
            const COLORREF topRgb = LerpColor(base, RGB(224, 236, 255),
                                              isPressed ? 0.02f : (0.05f + 0.05f * t));
            const COLORREF botRgb = LerpColor(base, RGB(8, 12, 20),
                                              isPressed ? 0.14f : 0.09f);
            fillTop = ToGdip(topRgb, 236);
            fillBot = ToGdip(botRgb, 228);

            const int rimA = isPressed ? 40 : static_cast<int>(64.0f + 38.0f * t);
            rimTop = Gdiplus::Color(static_cast<BYTE>(rimA), 226, 238, 255);
            rimBot = Gdiplus::Color(28, 148, 174, 210);
            specAlpha = isPressed ? 24 : static_cast<BYTE>(50.0f + 28.0f * t);
        } else {
            const COLORREF topRgb = LerpColor(base, RGB(255, 255, 255),
                                              isPressed ? 0.12f : (0.55f + 0.25f * t));
            const COLORREF botRgb = LerpColor(base, RGB(214, 224, 238),
                                              isPressed ? 0.34f : (0.16f - 0.05f * t));
            fillTop = ToGdip(topRgb, 246);
            fillBot = ToGdip(botRgb, 238);

            const int botRimA = isPressed ? 168 : static_cast<int>(156.0f + 32.0f * t);
            rimTop = Gdiplus::Color(isPressed ? 175 : 228, 255, 255, 255);
            rimBot = Gdiplus::Color(static_cast<BYTE>(botRimA), 170, 188, 212);
            specAlpha = isPressed ? 100 : static_cast<BYTE>(196.0f + 34.0f * t);
        }
    }

    Gdiplus::LinearGradientBrush fillBrush(
        Gdiplus::PointF(rect.X, rect.Y),
        Gdiplus::PointF(rect.X, rect.GetBottom()),
        fillTop, fillBot);
    fillBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    g.FillPath(&fillBrush, &path);

    // Top-edge specular sheen & curved inner rim highlight
    if (specAlpha > 0) {
        Gdiplus::GraphicsState st = g.Save();
        g.SetClip(&path, Gdiplus::CombineModeIntersect);

        const float sheenH = rect.Height * 0.44f;
        if (sheenH >= 2.0f) {
            const BYTE bandAlpha = isPrimary
                ? static_cast<BYTE>(isPressed ? 8 : (16.0f + 8.0f * t))
                : static_cast<BYTE>(isDark ? (isPressed ? 6 : (12.0f + 8.0f * t))
                                           : (isPressed ? 18 : (48.0f + 16.0f * t)));
            Gdiplus::LinearGradientBrush sheenBrush(
                Gdiplus::PointF(rect.X, rect.Y),
                Gdiplus::PointF(rect.X, rect.Y + sheenH),
                Gdiplus::Color(bandAlpha, 255, 255, 255),
                Gdiplus::Color(0, 255, 255, 255));
            sheenBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
            g.FillRectangle(&sheenBrush, rect.X, rect.Y, rect.Width, sheenH);
        }

        const float inset = 0.75f * scale;
        const Gdiplus::RectF innerRect(
            rect.X + inset, rect.Y + inset,
            rect.Width - 2.0f * inset, rect.Height - 2.0f * inset);
        if (innerRect.Width > 2.0f && innerRect.Height > 2.0f) {
            const float rimH = (std::min)(rect.Height * 0.55f, (std::max)(radius, 4.0f * scale) + 2.0f * scale);
            g.SetClip(Gdiplus::RectF(rect.X, rect.Y, rect.Width, rimH), Gdiplus::CombineModeIntersect);

            Gdiplus::GraphicsPath innerPath;
            AddRoundedRect(innerPath, innerRect, (std::max)(2.0f, radius - inset));

            Gdiplus::LinearGradientBrush specBrush(
                Gdiplus::PointF(innerRect.X, innerRect.Y),
                Gdiplus::PointF(innerRect.X, innerRect.Y + rimH),
                Gdiplus::Color(specAlpha, 255, 255, 255),
                Gdiplus::Color(0, 255, 255, 255));
            specBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
            Gdiplus::Pen specPen(&specBrush, UiMetrics::HAIRLINE_PX * scale);
            g.DrawPath(&specPen, &innerPath);
        }

        g.Restore(st);
    }

    // Crisp refractive border
    Gdiplus::LinearGradientBrush rimBrush(
        Gdiplus::PointF(rect.X, rect.Y),
        Gdiplus::PointF(rect.X, rect.GetBottom()),
        rimTop, rimBot);
    rimBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    Gdiplus::Pen rimPen(&rimBrush, UiMetrics::HAIRLINE_PX * scale);
    g.DrawPath(&rimPen, &path);
}

inline int LatencyCeiling(const std::vector<int>& history) {
    if (history.empty()) return 80;
    const int peak = *std::max_element(history.begin(), history.end());
    return peak > 80 ? std::min(300, peak + 20) : 80;
}

// A failed lookup occupies a time slot but has no latency. Start a new
// segment after each gap so a timeout never reads as a fast response.
inline void DrawLatencyTrace(Gdiplus::Graphics& g, const std::vector<int>& history,
                             Gdiplus::RectF plot, Gdiplus::Color color,
                             float stroke, float radius, bool fill) {
    if (history.empty()) return;
    const int ceiling = LatencyCeiling(history);
    const float step = plot.Width / static_cast<float>(std::max<size_t>(1, history.size() - 1));
    Gdiplus::Pen pen(color, stroke);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    Gdiplus::SolidBrush dot(color);
    Gdiplus::SolidBrush area(Gdiplus::Color(26, color.GetR(), color.GetG(), color.GetB()));
    std::vector<Gdiplus::PointF> points;
    points.reserve(history.size() + 2);
    for (size_t i = 0; i < history.size(); ++i) {
        if (history[i] < 0) continue;
        const float x = plot.GetRight() - step * static_cast<float>(history.size() - 1 - i);
        const float y = plot.GetBottom() - plot.Height * std::min(history[i], ceiling) / ceiling;
        points.emplace_back(x, y);
        const bool latest = i + 1 == history.size();
        if (!latest && history[i + 1] >= 0) continue;

        const int count = static_cast<int>(points.size());
        if (count > 1) {
            if (fill) {
                points.emplace_back(x, plot.GetBottom());
                points.emplace_back(points.front().X, plot.GetBottom());
                g.FillPolygon(&area, points.data(), count + 2);
            }
            g.DrawLines(&pen, points.data(), count);
        }
        if (latest || count == 1)
            g.FillEllipse(&dot, x - radius, y - radius, radius * 2, radius * 2);
        points.clear();
    }
}

// --- Type families ----------------------------------------------------------
// Interface: Segoe UI Variable Text (Windows 11) -> Segoe UI.
// Mono partner for IPs, DoH URLs and latencies: Cascadia Mono -> Consolas.
// Requires GDI+ to be started before the first call.

inline bool font_family_available(const wchar_t* name) {
    Gdiplus::FontFamily ff(name);
    return ff.GetLastStatus() == Gdiplus::Ok && ff.IsAvailable();
}

inline const wchar_t* get_ui_font_name() {
    return font_family_available(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
}

// Family for weight 600 text drawn with GDI+ (GDI+ has no semibold style flag)
inline const wchar_t* get_ui_semibold_font_name() {
    if (font_family_available(L"Segoe UI Variable Text Semibold")) return L"Segoe UI Variable Text Semibold";
    if (font_family_available(L"Segoe UI Semibold")) return L"Segoe UI Semibold";
    return L"Segoe UI";
}

inline const wchar_t* get_mono_font_name() {
    return font_family_available(L"Cascadia Mono") ? L"Cascadia Mono" : L"Consolas";
}

inline const wchar_t* get_display_font_name() {
    return font_family_available(L"Segoe UI Variable Display") ? L"Segoe UI Variable Display" : L"Segoe UI";
}

inline std::unique_ptr<Gdiplus::Font> create_gdip_font(
    const wchar_t* family,
    Gdiplus::REAL size,
    INT style = Gdiplus::FontStyleRegular,
    Gdiplus::Unit unit = Gdiplus::UnitPixel)
{
    Gdiplus::FontFamily ff(family);
    if (ff.GetLastStatus() == Gdiplus::Ok && ff.IsAvailable()) {
        return std::make_unique<Gdiplus::Font>(&ff, size, style, unit);
    }
    Gdiplus::FontFamily ffRegular(L"Segoe UI");
    return std::make_unique<Gdiplus::Font>(&ffRegular, size, style, unit);
}

inline std::unique_ptr<Gdiplus::Font> create_display_font(
    Gdiplus::REAL size,
    INT style = Gdiplus::FontStyleRegular,
    Gdiplus::Unit unit = Gdiplus::UnitPixel)
{
    return create_gdip_font(get_display_font_name(), size, style, unit);
}

inline std::unique_ptr<Gdiplus::Font> create_ui_font(
    Gdiplus::REAL size,
    INT style = Gdiplus::FontStyleRegular,
    Gdiplus::Unit unit = Gdiplus::UnitPixel)
{
    return create_gdip_font(get_ui_font_name(), size, style, unit);
}

inline std::unique_ptr<Gdiplus::Font> create_ui_semibold_font(
    Gdiplus::REAL size,
    Gdiplus::Unit unit = Gdiplus::UnitPixel)
{
    return create_gdip_font(get_ui_semibold_font_name(), size, Gdiplus::FontStyleRegular, unit);
}

inline std::unique_ptr<Gdiplus::Font> create_mono_font(
    Gdiplus::REAL size,
    INT style = Gdiplus::FontStyleRegular,
    Gdiplus::Unit unit = Gdiplus::UnitPixel)
{
    return create_gdip_font(get_mono_font_name(), size, style, unit);
}

// GDI HFONT helpers. `pxHeight` is the already DPI-scaled character height in pixels.
// Use FW_NORMAL (400) or FW_SEMIBOLD (600); never FW_BOLD.
inline HFONT create_ui_hfont(int pxHeight, int weight = FW_NORMAL) {
    return CreateFontW(-pxHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, get_ui_font_name());
}

inline HFONT create_mono_hfont(int pxHeight, int weight = FW_NORMAL) {
    return CreateFontW(-pxHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, get_mono_font_name());
}

// --- Window helpers ---------------------------------------------------------
inline void clamp_window_to_workarea(int& x, int& y, int& width, int& height, HMONITOR hMon) {
    RECT rcWork = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    if (hMon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi)) {
            rcWork = mi.rcWork;
        }
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcWork, 0);
    }

    const int workW = rcWork.right - rcWork.left;
    const int workH = rcWork.bottom - rcWork.top;
    if (workW > 0 && width > workW) width = workW;
    if (workH > 0 && height > workH) height = workH;
    if (x + width > rcWork.right) x = rcWork.right - width;
    if (y + height > rcWork.bottom) y = rcWork.bottom - height;
    if (x < rcWork.left) x = rcWork.left;
    if (y < rcWork.top) y = rcWork.top;
}

} // namespace quickdns
