#include "dns_manager.h"
#include "dialog_add_profile.h"
#include "encoding_utils.h"
#include "ui_palette.h"
#include "resource.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cwctype>
#include <iterator>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")
#endif

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

#ifndef DM_GETDEFID
#define DM_GETDEFID (WM_USER + 0)
#endif
#ifndef DM_SETDEFID
#define DM_SETDEFID (WM_USER + 1)
#endif
#ifndef DC_HASDEFID
#define DC_HASDEFID 0x534B
#endif

using QuickDns::Encoding::wide_to_utf8;

namespace {
    constexpr const wchar_t* DIALOG_CLASS_NAME = L"QuickDNS_AddProfileDialogClass";
    constexpr int DIALOG_CLIENT_WIDTH  = 600;
    constexpr int DIALOG_CLIENT_HEIGHT = 576;
    constexpr int DIALOG_MIN_CLIENT_W  = 480;
    constexpr int DIALOG_MIN_CLIENT_H  = 528;

    constexpr const wchar_t* HEADER_TITLE_TEXT = L"Добавить профиль DNS";
    constexpr const wchar_t* HEADER_SUB_TEXT   = L"Укажите адреса DNS и при необходимости добавьте шаблон DoH";

    constexpr const wchar_t* SMARTDNS_CARD_TITLE = L"Профиль SmartDNS";
    constexpr const wchar_t* SMARTDNS_SUB_TEXT   = L"Показывать профиль в каталоге и в тесте «Только SmartDNS»";

    UINT query_window_dpi(HWND hWnd) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        using GetDpiForSystemFn = UINT(WINAPI*)(void);
        static HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-function-type"
#endif
        static auto pfnGetDpiForWindow = hUser32
            ? reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(hUser32, "GetDpiForWindow"))
            : nullptr;
        static auto pfnGetDpiForSystem = hUser32
            ? reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(hUser32, "GetDpiForSystem"))
            : nullptr;
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

        if (hWnd && IsWindow(hWnd) && pfnGetDpiForWindow) {
            UINT dpi = pfnGetDpiForWindow(hWnd);
            if (dpi > 0) return dpi;
        }
        if (pfnGetDpiForSystem) {
            UINT dpi = pfnGetDpiForSystem();
            if (dpi > 0) return dpi;
        }
        HDC hdc = GetDC(hWnd);
        UINT dpi = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSY)) : 96u;
        if (hdc) ReleaseDC(hWnd, hdc);
        return dpi > 0 ? dpi : 96u;
    }

    BOOL adjust_window_rect_for_dpi(LPRECT lpRect, DWORD dwStyle, BOOL bMenu, DWORD dwExStyle, UINT dpi) {
        using AdjustWindowRectExForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        static HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-function-type"
#endif
        static auto pfnAdjustForDpi = hUser32
            ? reinterpret_cast<AdjustWindowRectExForDpiFn>(GetProcAddress(hUser32, "AdjustWindowRectExForDpi"))
            : nullptr;
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

        if (pfnAdjustForDpi) {
            return pfnAdjustForDpi(lpRect, dwStyle, bMenu, dwExStyle, dpi);
        }
        return AdjustWindowRectEx(lpRect, dwStyle, bMenu, dwExStyle);
    }

    RECT get_monitor_work_area(HWND hRefWnd) {
        HMONITOR hMon = (hRefWnd && IsWindow(hRefWnd))
            ? MonitorFromWindow(hRefWnd, MONITOR_DEFAULTTONEAREST)
            : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (hMon && GetMonitorInfoW(hMon, &mi)) {
            return mi.rcWork;
        }
        RECT rcFallback = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        return rcFallback;
    }

    struct ButtonAnimationState {
        float hover = 0.0f;
        float targetHover = 0.0f;
        bool isTracking = false;
        bool isPressed = false;
    };

    LRESULT CALLBACK AnimatedButtonSubclassProc(
        HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
        UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
    {
        auto* anim = reinterpret_cast<ButtonAnimationState*>(dwRefData);
        if (!anim) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

        switch (uMsg) {
        case BM_SETSTYLE:
            // Preserve BS_OWNERDRAW when IsDialogMessageW moves default focus across buttons
            InvalidateRect(hWnd, nullptr, FALSE);
            return 0;

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT && IsWindowEnabled(hWnd)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_ENABLE: {
            anim->hover = 0.0f;
            anim->targetHover = 0.0f;
            anim->isTracking = false;
            anim->isPressed = false;
            KillTimer(hWnd, 4001);
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_MOUSEMOVE: {
            if (!IsWindowEnabled(hWnd)) break;
            if (!anim->isTracking) {
                anim->isTracking = true;
                anim->targetHover = 1.0f;
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(TRACKMOUSEEVENT);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hWnd;
                TrackMouseEvent(&tme);
                SetTimer(hWnd, 4001, quickdns::UiMetrics::ANIM_TICK_MS, nullptr);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            anim->isTracking = false;
            anim->targetHover = 0.0f;
            SetTimer(hWnd, 4001, quickdns::UiMetrics::ANIM_TICK_MS, nullptr);
            break;
        }
        case WM_LBUTTONDOWN: {
            if (!IsWindowEnabled(hWnd)) break;
            anim->isPressed = true;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED: {
            if (anim->isPressed) {
                anim->isPressed = false;
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            break;
        }
        case WM_TIMER: {
            if (wParam == 4001) {
                anim->hover = quickdns::EaseOutStep(anim->hover, anim->targetHover);
                if (anim->hover == anim->targetHover) {
                    KillTimer(hWnd, 4001);
                }
                InvalidateRect(hWnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_NCDESTROY: {
            KillTimer(hWnd, 4001);
            RemovePropW(hWnd, L"QuickDnsAnim");
            delete anim;
            RemoveWindowSubclass(hWnd, AnimatedButtonSubclassProc, uIdSubclass);
            return 0;
        }
        default:
            break;
        }

        return DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    struct EditFieldState {
        AddProfileDialog* pDlg = nullptr;
        size_t fieldIndex = 0;
        bool isTracking = false;
    };

    LRESULT CALLBACK EditFieldSubclassProc(
        HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
        UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
    {
        auto* state = reinterpret_cast<EditFieldState*>(dwRefData);
        if (!state || !state->pDlg) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

        switch (uMsg) {
        case WM_SETFOCUS: {
            state->pDlg->set_field_focused(state->fieldIndex, true);
            break;
        }
        case WM_KILLFOCUS: {
            state->pDlg->set_field_focused(state->fieldIndex, false);
            break;
        }
        case WM_MOUSEMOVE: {
            if (!state->isTracking) {
                state->isTracking = true;
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(TRACKMOUSEEVENT);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hWnd;
                TrackMouseEvent(&tme);
                state->pDlg->set_field_hovered(state->fieldIndex, true);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            state->isTracking = false;
            state->pDlg->set_field_hovered(state->fieldIndex, false);
            break;
        }
        case WM_KEYDOWN: {
            if (wParam == VK_RETURN) {
                state->pDlg->on_save();
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                state->pDlg->on_cancel();
                return 0;
            }
            break;
        }
        case WM_CHAR: {
            if (wParam == VK_RETURN || wParam == VK_ESCAPE) {
                return 0;
            }
            if (wParam == 0x01) { // Ctrl+A Select All
                SendMessageW(hWnd, EM_SETSEL, 0, -1);
                return 0;
            }
            break;
        }
        case WM_NCDESTROY: {
            delete state;
            RemoveWindowSubclass(hWnd, EditFieldSubclassProc, uIdSubclass);
            return 0;
        }
        default:
            break;
        }

        return DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    void paint_child_canvas_bg(Gdiplus::Graphics& g, HWND hChild, int w, int h,
                               const quickdns::ColorPalette& pal, bool isDark, quickdns::UiStyle style) {
        const Gdiplus::RectF rc(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
        if (style != quickdns::UiStyle::LiquidGlass) {
            Gdiplus::SolidBrush br(quickdns::ToGdip(pal.bg));
            g.FillRectangle(&br, rc);
            return;
        }
        float topNorm = 0.5f;
        float botNorm = 0.5f;
        HWND hParent = GetParent(hChild);
        if (hParent && IsWindow(hParent)) {
            RECT rcParent{};
            RECT rcChild{};
            GetClientRect(hParent, &rcParent);
            GetWindowRect(hChild, &rcChild);
            MapWindowPoints(HWND_DESKTOP, hParent, reinterpret_cast<LPPOINT>(&rcChild), 2);
            int parentH = rcParent.bottom - rcParent.top;
            if (parentH > 0) {
                topNorm = static_cast<float>(rcChild.top) / static_cast<float>(parentH);
                botNorm = static_cast<float>(rcChild.bottom) / static_cast<float>(parentH);
            }
        }
        COLORREF topCol = quickdns::SampleCanvasColor(topNorm, pal, isDark, style);
        COLORREF botCol = quickdns::SampleCanvasColor(botNorm, pal, isDark, style);
        Gdiplus::LinearGradientBrush grad(
            Gdiplus::PointF(0.0f, 0.0f),
            Gdiplus::PointF(0.0f, static_cast<float>(h)),
            quickdns::ToGdip(topCol),
            quickdns::ToGdip(botCol));
        grad.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        g.FillRectangle(&grad, rc);
    }

    struct SmartDnsCardState {
        AddProfileDialog* pDlg = nullptr;
        float hover = 0.0f;
        float targetHover = 0.0f;
        float checkAnim = 0.0f;
        float targetCheck = 0.0f;
        bool isTracking = false;
        bool isPressed = false;
    };

    LRESULT CALLBACK SmartDnsCardSubclassProc(
        HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
        UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
    {
        auto* state = reinterpret_cast<SmartDnsCardState*>(dwRefData);
        if (!state || !state->pDlg) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

        switch (uMsg) {
        case WM_GETDLGCODE:
            return DLGC_BUTTON;

        case BM_SETSTYLE:
            InvalidateRect(hWnd, nullptr, FALSE);
            return 0;

        case BM_GETCHECK:
            return state->pDlg->is_smart_dns() ? BST_CHECKED : BST_UNCHECKED;

        case BM_SETCHECK:
            state->pDlg->set_smart_dns(wParam == BST_CHECKED);
            return 0;

        case BM_CLICK:
            if (IsWindowEnabled(hWnd)) {
                state->pDlg->toggle_smart_dns();
            }
            return 0;

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT && IsWindowEnabled(hWnd)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_MOUSEMOVE: {
            if (!IsWindowEnabled(hWnd)) break;
            if (!state->isTracking) {
                state->isTracking = true;
                state->targetHover = 1.0f;
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(TRACKMOUSEEVENT);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hWnd;
                TrackMouseEvent(&tme);
                SetTimer(hWnd, 4002, quickdns::UiMetrics::ANIM_TICK_MS, nullptr);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            state->isTracking = false;
            state->targetHover = 0.0f;
            SetTimer(hWnd, 4002, quickdns::UiMetrics::ANIM_TICK_MS, nullptr);
            break;
        }
        case WM_TIMER: {
            if (wParam == 4002) {
                state->targetCheck = state->pDlg->is_smart_dns() ? 1.0f : 0.0f;
                state->hover = quickdns::EaseOutStep(state->hover, state->targetHover);
                state->checkAnim = quickdns::EaseOutStep(state->checkAnim, state->targetCheck);
                if (state->hover == state->targetHover && state->checkAnim == state->targetCheck) {
                    KillTimer(hWnd, 4002);
                }
                InvalidateRect(hWnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            if (!IsWindowEnabled(hWnd)) return 0;
            SetFocus(hWnd);
            state->isPressed = true;
            SetCapture(hWnd);
            InvalidateRect(hWnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            if (state->isPressed) {
                state->isPressed = false;
                if (GetCapture() == hWnd) {
                    ReleaseCapture();
                }
                RECT rc{};
                GetClientRect(hWnd, &rc);
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                if (PtInRect(&rc, pt) && IsWindowEnabled(hWnd)) {
                    state->pDlg->toggle_smart_dns();
                } else {
                    InvalidateRect(hWnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_CAPTURECHANGED: {
            if (state->isPressed && reinterpret_cast<HWND>(lParam) != hWnd) {
                state->isPressed = false;
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            break;
        }
        case WM_KEYDOWN: {
            if (wParam == VK_SPACE && IsWindowEnabled(hWnd)) {
                if (!state->isPressed) {
                    state->isPressed = true;
                    InvalidateRect(hWnd, nullptr, FALSE);
                }
                return 0;
            }
            if (wParam == VK_RETURN) {
                state->pDlg->on_save();
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                state->pDlg->on_cancel();
                return 0;
            }
            break;
        }
        case WM_KEYUP: {
            if (wParam == VK_SPACE && IsWindowEnabled(hWnd)) {
                state->isPressed = false;
                state->pDlg->toggle_smart_dns();
                return 0;
            }
            break;
        }
        case WM_CHAR: {
            if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_SPACE) {
                return 0;
            }
            break;
        }
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc{};
            GetClientRect(hWnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            if (w <= 0 || h <= 0) {
                EndPaint(hWnd, &ps);
                return 0;
            }

            HDC hdcMem = CreateCompatibleDC(hdc);
            HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
            if (!hbmMem) {
                DeleteDC(hdcMem);
                EndPaint(hWnd, &ps);
                return 0;
            }
            HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

            const bool isDark = state->pDlg->is_dark_mode();
            const auto uiStyle = state->pDlg->ui_style();
            const auto pal = quickdns::GetPalette(isDark, uiStyle);
            const bool isChecked = state->pDlg->is_smart_dns();
            const bool hasFocus = (GetFocus() == hWnd);
            const float hoverVal = state->hover;
            const float checkVal = state->checkAnim;

            {
                Gdiplus::Graphics g(hdcMem);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

                // Match parent dialog canvas gradient so rounded corners blend seamlessly
                paint_child_canvas_bg(g, hWnd, w, h, pal, isDark, uiStyle);

                const float s = state->pDlg->dpf(1.0f);
                const float cardRadius = quickdns::CardRadius(uiStyle) * s;
                const float shadowReserve = (!isDark && uiStyle == quickdns::UiStyle::LiquidGlass) ? (2.0f * s) : 0.0f;
                const float cardH = static_cast<float>(h) - shadowReserve;
                Gdiplus::RectF cardRc(0.5f, 0.5f, static_cast<float>(w) - 1.0f, cardH - 1.0f);
                Gdiplus::GraphicsPath cardPath;
                quickdns::AddRoundedRect(cardPath, cardRc, cardRadius);

                const bool elevated = isChecked || (checkVal >= 0.5f);
                quickdns::DrawSurfaceCard(g, cardRc, cardRadius, pal, isDark, uiStyle, elevated, s);

                if (uiStyle != quickdns::UiStyle::LiquidGlass) {
                    if (state->isPressed || hoverVal > 0.005f || checkVal > 0.005f) {
                        // Quiet neutral surface step when checked or hovered (no colored card wash)
                        COLORREF baseFill  = quickdns::LerpColor(pal.cardBg, pal.surfaceRaised, checkVal);
                        COLORREF hoverFill = quickdns::LerpColor(pal.surfaceRaised, pal.surfaceHover, checkVal);
                        COLORREF curFill   = state->isPressed
                            ? pal.surfacePress
                            : quickdns::LerpColor(baseFill, hoverFill, hoverVal);

                        Gdiplus::SolidBrush cardFillBr(quickdns::ToGdip(curFill));
                        g.FillPath(&cardFillBr, &cardPath);

                        BYTE borderAlpha = static_cast<BYTE>(
                            quickdns::HAIRLINE_ALPHA + static_cast<int>(12.0f * checkVal + 14.0f * hoverVal));
                        Gdiplus::Pen cardBorderPen(quickdns::HairlineGdipColor(pal, borderAlpha),
                                                   quickdns::UiMetrics::HAIRLINE_PX * s);
                        g.DrawPath(&cardBorderPen, &cardPath);
                    }
                } else if (state->isPressed || hoverVal > 0.01f) {
                    Gdiplus::GraphicsState st = g.Save();
                    g.SetClip(&cardPath, Gdiplus::CombineModeIntersect);
                    if (state->isPressed) {
                        Gdiplus::SolidBrush pressBr(Gdiplus::Color(isDark ? 16 : 12, 0, 0, 0));
                        g.FillPath(&pressBr, &cardPath);
                    } else {
                        BYTE liftAlpha = static_cast<BYTE>((isDark ? 10.0f : 18.0f) * hoverVal);
                        Gdiplus::SolidBrush liftBr(Gdiplus::Color(liftAlpha, 255, 255, 255));
                        g.FillPath(&liftBr, &cardPath);
                    }
                    g.Restore(st);
                }

                if (hasFocus) {
                    quickdns::DrawFocusRing(g, pal, cardRc, cardRadius, s);
                }

                // Single boolean indicator: right-aligned 36x20 toggle switch pill
                const float padX = static_cast<float>(quickdns::UiMetrics::CARD_PAD) * s;
                const float swW  = static_cast<float>(quickdns::UiMetrics::ROW_DEFAULT) * s; // 36
                const float swH  = static_cast<float>(quickdns::UiMetrics::SPACE_20) * s;    // 20
                const float swX  = static_cast<float>(w) - padX - swW;
                const float swY  = (cardH - swH) * 0.5f;
                Gdiplus::RectF swRc(swX, swY, swW, swH);
                Gdiplus::GraphicsPath swPath;
                quickdns::AddRoundedRect(swPath, swRc, swH * 0.5f);

                COLORREF offTrack = quickdns::LerpColor(pal.surfaceHover, pal.textMuted, 0.25f);
                COLORREF offHover = quickdns::LerpColor(pal.surfaceHover, pal.textMuted, 0.40f);
                COLORREF neutralTrack = quickdns::LerpColor(offTrack, offHover, hoverVal);
                COLORREF activeTrack  = quickdns::LerpColor(pal.btnPrimaryBg, pal.btnPrimaryHover, hoverVal);
                COLORREF trackCol     = quickdns::LerpColor(neutralTrack, activeTrack, checkVal);

                Gdiplus::SolidBrush swBr(quickdns::ToGdip(trackCol));
                g.FillPath(&swBr, &swPath);

                if (!isChecked && checkVal < 0.95f) {
                    BYTE swBorderAlpha = static_cast<BYTE>((1.0f - checkVal) * 28.0f);
                    Gdiplus::Pen swBorderPen(quickdns::HairlineGdipColor(pal, swBorderAlpha),
                                             quickdns::UiMetrics::HAIRLINE_PX * s);
                    g.DrawPath(&swBorderPen, &swPath);
                } else if (uiStyle == quickdns::UiStyle::LiquidGlass && checkVal >= 0.95f) {
                    Gdiplus::Pen swActivePen(quickdns::ToGdip(pal.btnPrimaryBorder, 140),
                                             quickdns::UiMetrics::HAIRLINE_PX * s);
                    g.DrawPath(&swActivePen, &swPath);
                }

                const float thumbD   = 14.0f * s;
                const float thumbPad = (swH - thumbD) * 0.5f;
                const float thumbOff = swX + thumbPad;
                const float thumbOn  = swX + swW - thumbD - thumbPad;
                const float thumbX   = thumbOff + (thumbOn - thumbOff) * checkVal;
                const float thumbY   = swY + thumbPad;

                COLORREF neutralThumb = isDark ? pal.textPrimary : pal.cardBg;
                COLORREF thumbCol     = quickdns::LerpColor(neutralThumb, pal.btnPrimaryText, checkVal);
                Gdiplus::SolidBrush thumbBr(quickdns::ToGdip(thumbCol));
                g.FillEllipse(&thumbBr, thumbX, thumbY, thumbD, thumbD);

                // Title + description aligned to innerX column (padX = 16)
                auto fontTitle = quickdns::create_ui_semibold_font(static_cast<float>(quickdns::UiMetrics::FONT_BODY) * s);
                auto fontSub   = quickdns::create_ui_font(static_cast<float>(quickdns::UiMetrics::FONT_SMALL) * s);

                Gdiplus::SolidBrush priBr(quickdns::ToGdip(pal.textPrimary));
                Gdiplus::SolidBrush secBr(quickdns::ToGdip(pal.textSecondary));

                const float textLeft = padX;
                const float titleY   = static_cast<float>(quickdns::UiMetrics::SPACE_16) * s;
                g.DrawString(SMARTDNS_CARD_TITLE, -1, fontTitle.get(), Gdiplus::PointF(textLeft, titleY), &priBr);

                Gdiplus::StringFormat sfSub;
                sfSub.SetTrimming(Gdiplus::StringTrimmingWord);
                sfSub.SetFormatFlags(Gdiplus::StringFormatFlagsNoClip);
                const float subY = static_cast<float>(quickdns::UiMetrics::ROW_DEFAULT) * s; // 36
                const float subW = std::max(64.0f * s, swX - textLeft - static_cast<float>(quickdns::UiMetrics::GROUP_GAP) * s);
                const float subH = std::max(16.0f * s, cardH - subY - static_cast<float>(quickdns::UiMetrics::SPACE_12) * s);
                g.DrawString(SMARTDNS_SUB_TEXT, -1, fontSub.get(), Gdiplus::RectF(textLeft, subY, subW, subH), &sfSub, &secBr);
            }

            BitBlt(hdc, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);
            SelectObject(hdcMem, oldBmp);
            DeleteObject(hbmMem);
            DeleteDC(hdcMem);
            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_NCDESTROY: {
            KillTimer(hWnd, 4002);
            RemovePropW(hWnd, L"QuickDnsSmartCard");
            delete state;
            RemoveWindowSubclass(hWnd, SmartDnsCardSubclassProc, uIdSubclass);
            return 0;
        }
        default:
            break;
        }

        return DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }
}

int AddProfileDialog::dp(int px) const {
    float s = (m_activeFontScale > 0.0f) ? m_activeFontScale : (static_cast<float>(m_dpi) / 96.0f);
    return static_cast<int>(std::lround(static_cast<float>(px) * s));
}

float AddProfileDialog::dpf(float px) const {
    float s = (m_activeFontScale > 0.0f) ? m_activeFontScale : (static_cast<float>(m_dpi) / 96.0f);
    return px * s;
}

void AddProfileDialog::set_smart_dns(bool enabled) {
    if (m_isSmartDns != enabled) {
        m_isSmartDns = enabled;
        if (m_hCheckSmartDns && IsWindow(m_hCheckSmartDns)) {
            auto* state = reinterpret_cast<SmartDnsCardState*>(GetPropW(m_hCheckSmartDns, L"QuickDnsSmartCard"));
            if (state) {
                state->targetCheck = enabled ? 1.0f : 0.0f;
                SetTimer(m_hCheckSmartDns, 4002, quickdns::UiMetrics::ANIM_TICK_MS, nullptr);
            }
            InvalidateRect(m_hCheckSmartDns, nullptr, FALSE);
        }
    }
}

void AddProfileDialog::toggle_smart_dns() {
    set_smart_dns(!m_isSmartDns);
}

void AddProfileDialog::invalidate_field_box(size_t index) {
    if (index >= m_fieldRects.size() || !m_hWnd || !IsWindow(m_hWnd)) return;
    RECT rcInv = m_fieldRects[index];
    int pad = std::max(4, dp(quickdns::UiMetrics::SPACE_4));
    InflateRect(&rcInv, pad, pad);
    InvalidateRect(m_hWnd, &rcInv, FALSE);
}

void AddProfileDialog::set_field_focused(size_t index, bool focused) {
    if (index >= m_fieldFocused.size()) return;
    if (m_fieldFocused[index] != focused) {
        m_fieldFocused[index] = focused;
        invalidate_field_box(index);
    }
}

void AddProfileDialog::set_field_hovered(size_t index, bool hovered) {
    if (index >= m_fieldEditHovered.size()) return;
    if (m_fieldEditHovered[index] != hovered) {
        m_fieldEditHovered[index] = hovered;
        invalidate_field_box(index);
    }
}

std::optional<DnsProfile> AddProfileDialog::show(HWND hParent, HINSTANCE hInstance, bool isDarkMode,
                                                  quickdns::UiStyle uiStyle,
                                                  const std::wstring& defaultPriIp,
                                                  const std::wstring& defaultSecIp) {
    AddProfileDialog dlg(hParent, hInstance, isDarkMode, uiStyle, defaultPriIp, defaultSecIp);
    if (!dlg.create_dialog_window()) {
        return std::nullopt;
    }

    if (hParent && IsWindow(hParent)) {
        EnableWindow(hParent, FALSE);
    }

    MSG msg{};
    BOOL bRet = 1;
    while (!dlg.m_finished && (bRet = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
        if (bRet == -1) {
            break;
        }

        if (dlg.m_hWnd && (msg.hwnd == dlg.m_hWnd || IsChild(dlg.m_hWnd, msg.hwnd))) {
            if (msg.message == WM_KEYDOWN) {
                if (msg.wParam == VK_ESCAPE) {
                    dlg.on_cancel();
                    continue;
                }
                if (msg.wParam == VK_RETURN) {
                    if (GetFocus() == dlg.m_hBtnCancel) {
                        dlg.on_cancel();
                    } else {
                        dlg.on_save();
                    }
                    continue;
                }
            }
        }

        if (!dlg.m_hWnd || !IsDialogMessageW(dlg.m_hWnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (!dlg.m_finished && bRet == 0) {
        PostQuitMessage(static_cast<int>(msg.wParam));
    }

    if (dlg.m_hWnd && IsWindow(dlg.m_hWnd)) {
        ShowWindow(dlg.m_hWnd, SW_HIDE);
    }

    if (hParent && IsWindow(hParent)) {
        EnableWindow(hParent, TRUE);
        if (IsWindowVisible(hParent)) {
            SetForegroundWindow(hParent);
        }
    }

    if (dlg.m_hWnd && IsWindow(dlg.m_hWnd)) {
        DestroyWindow(dlg.m_hWnd);
        dlg.m_hWnd = nullptr;
    }

    return dlg.m_result;
}

AddProfileDialog::AddProfileDialog(HWND hParent, HINSTANCE hInstance, bool isDarkMode,
                                   quickdns::UiStyle uiStyle,
                                   const std::wstring& defaultPriIp,
                                   const std::wstring& defaultSecIp)
    : m_hParent(hParent)
    , m_hInstance(hInstance)
    , m_isDarkMode(isDarkMode)
    , m_uiStyle(uiStyle)
    , m_defaultPriIp(defaultPriIp)
    , m_defaultSecIp(defaultSecIp)
{
    m_dpi = query_window_dpi(m_hParent);
    auto pal = quickdns::GetPalette(m_isDarkMode, m_uiStyle);
    m_hbrBg = CreateSolidBrush(pal.bg);
    m_hbrCard = CreateSolidBrush(pal.cardBg);
    m_hbrInput = CreateSolidBrush(pal.surfaceRaised);

    setup_fonts(static_cast<float>(m_dpi) / 96.0f);
}

AddProfileDialog::~AddProfileDialog() {
    if (m_hFontRegular) DeleteObject(m_hFontRegular);
    if (m_hFontSemibold) DeleteObject(m_hFontSemibold);
    if (m_hFontMono) DeleteObject(m_hFontMono);

    if (m_hbrBg) DeleteObject(m_hbrBg);
    if (m_hbrCard) DeleteObject(m_hbrCard);
    if (m_hbrInput) DeleteObject(m_hbrInput);

    UnregisterClassW(DIALOG_CLASS_NAME, m_hInstance);
}

void AddProfileDialog::setup_fonts(float scale) {
    scale = std::clamp(scale, 0.75f, 3.0f);
    if (std::abs(m_activeFontScale - scale) < 0.005f && m_hFontRegular && m_hFontSemibold && m_hFontMono) {
        return;
    }
    m_activeFontScale = scale;

    if (m_hFontRegular)  { DeleteObject(m_hFontRegular);  m_hFontRegular = nullptr; }
    if (m_hFontSemibold) { DeleteObject(m_hFontSemibold); m_hFontSemibold = nullptr; }
    if (m_hFontMono)     { DeleteObject(m_hFontMono);     m_hFontMono = nullptr; }

    auto scPx = [scale](int px) -> int {
        return std::max(8, static_cast<int>(std::lround(static_cast<float>(px) * scale)));
    };

    m_hFontRegular  = quickdns::create_ui_hfont(scPx(quickdns::UiMetrics::FONT_BODY), FW_NORMAL);
    m_hFontSemibold = quickdns::create_ui_hfont(scPx(quickdns::UiMetrics::FONT_BODY), FW_SEMIBOLD);
    m_hFontMono     = quickdns::create_mono_hfont(scPx(quickdns::UiMetrics::FONT_MONO), FW_NORMAL);
}

void AddProfileDialog::apply_fonts_to_controls() {
    HWND uiEdits[] = { m_hEditName, m_hEditDesc };
    for (HWND hEd : uiEdits) {
        if (hEd && IsWindow(hEd)) {
            SendMessageW(hEd, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontRegular), TRUE);
        }
    }
    HWND monoEdits[] = { m_hEditPri, m_hEditSec, m_hEditDoh };
    for (HWND hEd : monoEdits) {
        if (hEd && IsWindow(hEd)) {
            SendMessageW(hEd, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontMono), TRUE);
        }
    }
    if (m_hCheckSmartDns && IsWindow(m_hCheckSmartDns)) {
        InvalidateRect(m_hCheckSmartDns, nullptr, FALSE);
    }
    if (m_hBtnCancel && IsWindow(m_hBtnCancel)) {
        InvalidateRect(m_hBtnCancel, nullptr, FALSE);
    }
    if (m_hBtnSave && IsWindow(m_hBtnSave)) {
        InvalidateRect(m_hBtnSave, nullptr, FALSE);
    }
}

bool AddProfileDialog::create_dialog_window() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = &AddProfileDialog::dialog_proc_thunk;
    wc.hInstance = m_hInstance;
    wc.hIcon = LoadIconW(m_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = LoadIconW(m_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = DIALOG_CLASS_NAME;
    RegisterClassExW(&wc);

    DWORD dwStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_VISIBLE;
    DWORD dwExStyle = WS_EX_DLGMODALFRAME;

    int targetClientW = MulDiv(DIALOG_CLIENT_WIDTH, static_cast<int>(m_dpi), 96);
    int targetClientH = MulDiv(DIALOG_CLIENT_HEIGHT, static_cast<int>(m_dpi), 96);
    RECT wr = { 0, 0, targetClientW, targetClientH };
    adjust_window_rect_for_dpi(&wr, dwStyle, FALSE, dwExStyle, m_dpi);
    int winWidth = wr.right - wr.left;
    int winHeight = wr.bottom - wr.top;

    RECT rcWork = get_monitor_work_area(m_hParent);
    int workW = std::max(280, static_cast<int>(rcWork.right - rcWork.left));
    int workH = std::max(280, static_cast<int>(rcWork.bottom - rcWork.top));
    winWidth = std::min(winWidth, workW);
    winHeight = std::min(winHeight, workH);

    int posX = rcWork.left + (workW - winWidth) / 2;
    int posY = rcWork.top + (workH - winHeight) / 2;
    RECT parentRect{};
    if (m_hParent && IsWindow(m_hParent) && !IsIconic(m_hParent) && IsWindowVisible(m_hParent) &&
        GetWindowRect(m_hParent, &parentRect)) {
        posX = parentRect.left + ((parentRect.right - parentRect.left) - winWidth) / 2;
        posY = parentRect.top + ((parentRect.bottom - parentRect.top) - winHeight) / 2;
    }
    posX = std::clamp(posX, static_cast<int>(rcWork.left), std::max(static_cast<int>(rcWork.left), static_cast<int>(rcWork.right) - winWidth));
    posY = std::clamp(posY, static_cast<int>(rcWork.top), std::max(static_cast<int>(rcWork.top), static_cast<int>(rcWork.bottom) - winHeight));

    m_hWnd = CreateWindowExW(
        dwExStyle,
        DIALOG_CLASS_NAME,
        HEADER_TITLE_TEXT,
        dwStyle,
        posX, posY,
        winWidth, winHeight,
        m_hParent,
        nullptr,
        m_hInstance,
        this
    );

    if (!m_hWnd) {
        return false;
    }

    UINT actualDpi = query_window_dpi(m_hWnd);
    if (actualDpi != m_dpi) {
        m_dpi = actualDpi;
        setup_fonts(static_cast<float>(m_dpi) / 96.0f);
    }

    HICON hIcon = LoadIconW(m_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (hIcon) {
        SendMessageW(m_hWnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hIcon));
        SendMessageW(m_hWnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIcon));
    }

    apply_theme();
    create_controls();
    SetFocus(m_hEditName);
    return true;
}

void AddProfileDialog::apply_theme() {
    quickdns::ApplyWindowStyleBackdrop(m_hWnd, m_isDarkMode, m_uiStyle);
}

AddProfileDialog::LayoutMetrics AddProfileDialog::compute_layout(int clientW, int clientH) const {
    using M = quickdns::UiMetrics;

    float dpiScale = static_cast<float>(m_dpi) / 96.0f;
    float fitScaleH = (clientH > 0) ? (static_cast<float>(clientH) / static_cast<float>(DIALOG_CLIENT_HEIGHT)) : dpiScale;
    float s = std::clamp(std::min(dpiScale, fitScaleH), 0.75f, 3.0f);

    auto sc = [s](int px) -> int {
        return static_cast<int>(std::lround(static_cast<float>(px) * s));
    };

    LayoutMetrics lm{};
    lm.scale    = s;
    lm.marginX  = sc(M::MARGIN_DIALOG); // 24
    lm.contentW = std::max(sc(224), clientW - 2 * lm.marginX);

    lm.headerTitleY = sc(M::SPACE_16);  // 16
    lm.headerSubY   = sc(40);           // 16 + 24
    lm.headerSubH   = sc(M::BODY_LINE_H); // 20
    lm.headerSepY   = sc(72);           // 40 + 20 + 12

    lm.cardTop = sc(88);                // 72 + 16
    lm.cardPad = sc(M::CARD_PAD);       // 16
    lm.innerX  = lm.marginX + lm.cardPad;
    lm.innerW  = std::max(sc(184), lm.contentW - 2 * lm.cardPad);
    lm.colGap  = sc(M::GROUP_GAP);      // 16
    lm.colW    = std::max(sc(80), (lm.innerW - lm.colGap) / 2);

    lm.fieldH        = sc(M::ROW_DEFAULT); // 36
    lm.innerEditPadX = sc(M::SPACE_12);    // 12
    lm.labelOffsetY  = sc(M::LABEL_H + M::LABEL_GAP); // 20

    int measuredUiH   = sc(M::BODY_LINE_H);
    int measuredMonoH = sc(M::BODY_LINE_H);
    if (m_hWnd && IsWindow(m_hWnd)) {
        HDC hdc = GetDC(m_hWnd);
        if (hdc) {
            if (m_hFontRegular) {
                HGDIOBJ oldFont = SelectObject(hdc, m_hFontRegular);
                TEXTMETRICW tm{};
                if (GetTextMetricsW(hdc, &tm) && tm.tmHeight > 0) {
                    measuredUiH = static_cast<int>(tm.tmHeight) + sc(2);
                }
                SelectObject(hdc, oldFont);
            }
            if (m_hFontMono) {
                HGDIOBJ oldFont = SelectObject(hdc, m_hFontMono);
                TEXTMETRICW tm{};
                if (GetTextMetricsW(hdc, &tm) && tm.tmHeight > 0) {
                    measuredMonoH = static_cast<int>(tm.tmHeight) + sc(2);
                }
                SelectObject(hdc, oldFont);
            }
            ReleaseDC(m_hWnd, hdc);
        }
    }

    lm.innerEditH       = std::clamp(measuredUiH,   sc(16), std::max(sc(16), lm.fieldH - sc(8)));
    lm.innerEditOffsetY = std::max(2, (lm.fieldH - lm.innerEditH) / 2);
    lm.innerMonoH       = std::clamp(measuredMonoH, sc(16), std::max(sc(16), lm.fieldH - sc(8)));
    lm.innerMonoOffsetY = std::max(2, (lm.fieldH - lm.innerMonoH) / 2);

    const int stepBetweenFields = lm.fieldH + sc(M::GROUP_GAP) + lm.labelOffsetY; // 36 + 16 + 20 = 72
    lm.yName         = lm.cardTop + lm.cardPad + lm.labelOffsetY;                 // 88 + 16 + 20 = 124
    lm.yIpRow        = lm.yName + stepBetweenFields;                              // 196
    lm.cardInnerSepY = lm.yIpRow + lm.fieldH + sc(M::GROUP_GAP);                  // 248 (16 below IP row)
    lm.yDoh          = lm.cardInnerSepY + sc(M::GROUP_GAP) + lm.labelOffsetY;     // 284 (16 below sep + 20 label)
    lm.yDesc         = lm.yDoh + stepBetweenFields;                               // 356
    lm.cardH         = (lm.yDesc + lm.fieldH + lm.cardPad) - lm.cardTop;          // 320

    lm.ySmart = lm.cardTop + lm.cardH + sc(M::SPACE_12);                          // 420

    int subTextH = sc(M::BODY_LINE_H);
    if (m_hWnd && IsWindow(m_hWnd)) {
        HDC hdc = GetDC(m_hWnd);
        if (hdc) {
            Gdiplus::Graphics g(hdc);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            auto fontSub = quickdns::create_ui_font(static_cast<float>(M::FONT_SMALL) * s);
            Gdiplus::StringFormat sfSub;
            sfSub.SetTrimming(Gdiplus::StringTrimmingWord);
            sfSub.SetFormatFlags(Gdiplus::StringFormatFlagsNoClip);
            Gdiplus::RectF measuredBounds;
            // Reserve left pad (16) + right pad (16) + switch (36) + gap (16) = 84
            float maxSubW = static_cast<float>(std::max(sc(80), lm.contentW - sc(84)));
            g.MeasureString(SMARTDNS_SUB_TEXT, -1, fontSub.get(), Gdiplus::SizeF(maxSubW, 0.0f), &sfSub, &measuredBounds);
            subTextH = std::max(sc(M::BODY_LINE_H), static_cast<int>(std::ceil(measuredBounds.Height)));
            ReleaseDC(m_hWnd, hdc);
        }
    }
    int rawSmartH = sc(M::ROW_DEFAULT) + subTextH + sc(M::SPACE_16);
    int gridStep  = std::max(1, sc(M::SPACE_4));
    lm.smartH     = std::max(sc(72), ((rawSmartH + gridStep - 1) / gridStep) * gridStep);

    lm.btnH       = sc(M::ROW_DEFAULT); // 36
    lm.btnCancelW = sc(104);
    lm.btnSaveW   = sc(168);
    lm.btnGap     = sc(M::ITEM_GAP);    // 8

    if (lm.btnCancelW + lm.btnSaveW + lm.btnGap > lm.contentW) {
        lm.btnCancelW = std::max(sc(72), (lm.contentW - lm.btnGap) * 2 / 5);
        lm.btnSaveW   = std::max(sc(96), lm.contentW - lm.btnGap - lm.btnCancelW);
    }

    int naturalFooterSepY = lm.ySmart + lm.smartH + sc(M::GROUP_GAP);   // +16
    int naturalButtonsY   = naturalFooterSepY + sc(M::GROUP_GAP);       // +16
    int bottomMargin      = sc(M::GROUP_GAP);                           // 16

    if (clientH > naturalButtonsY + lm.btnH + bottomMargin) {
        lm.yButtons   = clientH - lm.btnH - bottomMargin;
        lm.footerSepY = lm.yButtons - sc(M::GROUP_GAP);
    } else {
        lm.footerSepY = naturalFooterSepY;
        lm.yButtons   = naturalButtonsY;
        if (clientH > 0 && lm.yButtons + lm.btnH + sc(M::SPACE_8) > clientH) {
            lm.yButtons   = std::max(lm.ySmart + lm.smartH + sc(M::SPACE_8), clientH - lm.btnH - sc(M::SPACE_8));
            lm.footerSepY = std::max(lm.ySmart + lm.smartH + sc(M::SPACE_4), lm.yButtons - sc(M::SPACE_8));
        }
    }

    return lm;
}

void AddProfileDialog::attach_edit_effects(HWND hEdit, size_t fieldIndex, UINT_PTR subclassId) {
    if (!hEdit) return;
    auto* state = new EditFieldState();
    state->pDlg = this;
    state->fieldIndex = fieldIndex;
    SetWindowSubclass(hEdit, EditFieldSubclassProc, subclassId, reinterpret_cast<DWORD_PTR>(state));
}

void AddProfileDialog::create_controls() {
    RECT rcClient{};
    GetClientRect(m_hWnd, &rcClient);
    LayoutMetrics lm = compute_layout(rcClient.right - rcClient.left, rcClient.bottom - rcClient.top);
    setup_fonts(lm.scale);
    lm = compute_layout(rcClient.right - rcClient.left, rcClient.bottom - rcClient.top);

    const int fullEditW = std::max(60, lm.innerW - 2 * lm.innerEditPadX);
    const int colEditW  = std::max(50, lm.colW - 2 * lm.innerEditPadX);
    const int col2X     = lm.innerX + lm.colW + lm.colGap;
    const int col2W     = std::max(80, (lm.innerX + lm.innerW) - col2X);
    const int col2EditW = std::max(50, col2W - 2 * lm.innerEditPadX);

    m_hEditName = CreateWindowExW(0, WC_EDITW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        lm.innerX + lm.innerEditPadX, lm.yName + lm.innerEditOffsetY, fullEditW, lm.innerEditH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_NAME)), m_hInstance, nullptr);
    SendMessageW(m_hEditName, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontRegular), TRUE);
    SendMessageW(m_hEditName, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"DNS-AI"));
    attach_edit_effects(m_hEditName, static_cast<size_t>(FieldIndex::Name), 501);

    m_hEditPri = CreateWindowExW(0, WC_EDITW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        lm.innerX + lm.innerEditPadX, lm.yIpRow + lm.innerMonoOffsetY, colEditW, lm.innerMonoH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_PRI_IPV4)), m_hInstance, nullptr);
    SendMessageW(m_hEditPri, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontMono), TRUE);
    SendMessageW(m_hEditPri, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"194.87.196.13"));
    attach_edit_effects(m_hEditPri, static_cast<size_t>(FieldIndex::PrimaryIpv4), 502);

    m_hEditSec = CreateWindowExW(0, WC_EDITW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        col2X + lm.innerEditPadX, lm.yIpRow + lm.innerMonoOffsetY, col2EditW, lm.innerMonoH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_SEC_IPV4)), m_hInstance, nullptr);
    SendMessageW(m_hEditSec, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontMono), TRUE);
    SendMessageW(m_hEditSec, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"45.151.102.219"));
    attach_edit_effects(m_hEditSec, static_cast<size_t>(FieldIndex::SecondaryIpv4), 503);

    m_hEditDoh = CreateWindowExW(0, WC_EDITW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        lm.innerX + lm.innerEditPadX, lm.yDoh + lm.innerMonoOffsetY, fullEditW, lm.innerMonoH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_DOH)), m_hInstance, nullptr);
    SendMessageW(m_hEditDoh, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontMono), TRUE);
    SendMessageW(m_hEditDoh, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"https://dns.dns-ai.ru/dns-query"));
    attach_edit_effects(m_hEditDoh, static_cast<size_t>(FieldIndex::DohTemplate), 504);

    m_hEditDesc = CreateWindowExW(0, WC_EDITW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        lm.innerX + lm.innerEditPadX, lm.yDesc + lm.innerEditOffsetY, fullEditW, lm.innerEditH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_DESC)), m_hInstance, nullptr);
    SendMessageW(m_hEditDesc, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontRegular), TRUE);
    SendMessageW(m_hEditDesc, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Заметка или список сервисов"));
    attach_edit_effects(m_hEditDesc, static_cast<size_t>(FieldIndex::Description), 505);

    m_hCheckSmartDns = CreateWindowExW(0, WC_BUTTONW, SMARTDNS_CARD_TITLE,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        lm.marginX, lm.ySmart, lm.contentW, lm.smartH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHECK_SMARTDNS)), m_hInstance, nullptr);

    auto* chkState = new SmartDnsCardState();
    chkState->pDlg = this;
    chkState->checkAnim = m_isSmartDns ? 1.0f : 0.0f;
    chkState->targetCheck = chkState->checkAnim;
    SetPropW(m_hCheckSmartDns, L"QuickDnsSmartCard", reinterpret_cast<HANDLE>(chkState));
    SetWindowSubclass(m_hCheckSmartDns, SmartDnsCardSubclassProc, 401, reinterpret_cast<DWORD_PTR>(chkState));

    const int saveX   = lm.marginX + lm.contentW - lm.btnSaveW;
    const int cancelX = saveX - lm.btnGap - lm.btnCancelW;

    m_hBtnCancel = CreateWindowExW(0, WC_BUTTONW, L"Отмена",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        cancelX, lm.yButtons, lm.btnCancelW, lm.btnH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_CANCEL_PROFILE)), m_hInstance, nullptr);

    m_hBtnSave = CreateWindowExW(0, WC_BUTTONW, L"Сохранить профиль",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        saveX, lm.yButtons, lm.btnSaveW, lm.btnH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SAVE_PROFILE)), m_hInstance, nullptr);

    attach_button_effects(m_hBtnCancel, 302);
    attach_button_effects(m_hBtnSave, 301);

    if (!m_defaultPriIp.empty()) {
        SetWindowTextW(m_hEditPri, m_defaultPriIp.c_str());
        SetWindowTextW(m_hEditName, L"DNS адаптера");
    }
    if (!m_defaultSecIp.empty()) {
        SetWindowTextW(m_hEditSec, m_defaultSecIp.c_str());
    }

    reposition_controls();
}

void AddProfileDialog::reposition_controls() {
    if (!m_hWnd || !IsWindow(m_hWnd)) return;
    RECT rcClient{};
    GetClientRect(m_hWnd, &rcClient);
    int clientW = rcClient.right - rcClient.left;
    int clientH = rcClient.bottom - rcClient.top;
    if (clientW < 200 || clientH < 200) return;

    LayoutMetrics lm = compute_layout(clientW, clientH);
    float prevScale = m_activeFontScale;
    setup_fonts(lm.scale);
    if (std::abs(prevScale - m_activeFontScale) >= 0.005f) {
        apply_fonts_to_controls();
        lm = compute_layout(clientW, clientH);
    }

    const int fullEditW = std::max(60, lm.innerW - 2 * lm.innerEditPadX);
    const int colEditW  = std::max(50, lm.colW - 2 * lm.innerEditPadX);
    const int col2X     = lm.innerX + lm.colW + lm.colGap;
    const int col2W     = std::max(80, (lm.innerX + lm.innerW) - col2X);
    const int col2EditW = std::max(50, col2W - 2 * lm.innerEditPadX);

    m_fieldRects[static_cast<size_t>(FieldIndex::Name)]          = { lm.innerX, lm.yName,  lm.innerX + lm.innerW, lm.yName + lm.fieldH };
    m_fieldRects[static_cast<size_t>(FieldIndex::PrimaryIpv4)]   = { lm.innerX, lm.yIpRow, lm.innerX + lm.colW,   lm.yIpRow + lm.fieldH };
    m_fieldRects[static_cast<size_t>(FieldIndex::SecondaryIpv4)] = { col2X,     lm.yIpRow, col2X + col2W,         lm.yIpRow + lm.fieldH };
    m_fieldRects[static_cast<size_t>(FieldIndex::DohTemplate)]   = { lm.innerX, lm.yDoh,   lm.innerX + lm.innerW, lm.yDoh + lm.fieldH };
    m_fieldRects[static_cast<size_t>(FieldIndex::Description)]   = { lm.innerX, lm.yDesc,  lm.innerX + lm.innerW, lm.yDesc + lm.fieldH };

    if (m_hEditName) SetWindowPos(m_hEditName, nullptr, lm.innerX + lm.innerEditPadX, lm.yName + lm.innerEditOffsetY, fullEditW, lm.innerEditH, SWP_NOZORDER);
    if (m_hEditPri)  SetWindowPos(m_hEditPri,  nullptr, lm.innerX + lm.innerEditPadX, lm.yIpRow + lm.innerMonoOffsetY, colEditW, lm.innerMonoH, SWP_NOZORDER);
    if (m_hEditSec)  SetWindowPos(m_hEditSec,  nullptr, col2X + lm.innerEditPadX,     lm.yIpRow + lm.innerMonoOffsetY, col2EditW, lm.innerMonoH, SWP_NOZORDER);
    if (m_hEditDoh)  SetWindowPos(m_hEditDoh,  nullptr, lm.innerX + lm.innerEditPadX, lm.yDoh + lm.innerMonoOffsetY, fullEditW, lm.innerMonoH, SWP_NOZORDER);
    if (m_hEditDesc) SetWindowPos(m_hEditDesc, nullptr, lm.innerX + lm.innerEditPadX, lm.yDesc + lm.innerEditOffsetY, fullEditW, lm.innerEditH, SWP_NOZORDER);

    m_smartCardRect = { lm.marginX, lm.ySmart, lm.marginX + lm.contentW, lm.ySmart + lm.smartH };
    if (m_hCheckSmartDns) {
        SetWindowPos(m_hCheckSmartDns, nullptr, lm.marginX, lm.ySmart, lm.contentW, lm.smartH, SWP_NOZORDER);
    }

    const int saveX   = lm.marginX + lm.contentW - lm.btnSaveW;
    const int cancelX = saveX - lm.btnGap - lm.btnCancelW;
    if (m_hBtnCancel) SetWindowPos(m_hBtnCancel, nullptr, cancelX, lm.yButtons, lm.btnCancelW, lm.btnH, SWP_NOZORDER);
    if (m_hBtnSave)   SetWindowPos(m_hBtnSave,   nullptr, saveX,   lm.yButtons, lm.btnSaveW,   lm.btnH, SWP_NOZORDER);

    InvalidateRect(m_hWnd, nullptr, TRUE);
}

void AddProfileDialog::attach_button_effects(HWND hBtn, UINT_PTR subclassId) {
    if (!hBtn) return;
    auto* anim = new ButtonAnimationState();
    SetPropW(hBtn, L"QuickDnsAnim", reinterpret_cast<HANDLE>(anim));
    SetWindowSubclass(hBtn, AnimatedButtonSubclassProc, subclassId, reinterpret_cast<DWORD_PTR>(anim));
}

void AddProfileDialog::draw_custom_button(DRAWITEMSTRUCT* pDis) {
    if (!pDis) return;

    HDC hdc = pDis->hDC;
    RECT rc = pDis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const auto pal = quickdns::GetPalette(m_isDarkMode, m_uiStyle);
    const bool isPrimary  = (pDis->CtlID == IDC_BTN_SAVE_PROFILE);
    const bool isDisabled = (pDis->itemState & ODS_DISABLED) != 0;
    const bool hasFocus   = ((pDis->itemState & ODS_FOCUS) != 0) || (GetFocus() == pDis->hwndItem);

    auto* anim = reinterpret_cast<ButtonAnimationState*>(GetPropW(pDis->hwndItem, L"QuickDnsAnim"));
    const float hoverVal = anim ? anim->hover : 0.0f;
    const bool isHovered = anim && (anim->isTracking || hoverVal > 0.01f);
    const bool isPressed = ((pDis->itemState & ODS_SELECTED) != 0) || (anim && anim->isPressed);

    COLORREF textColor{};
    if (isDisabled) {
        textColor = pal.textDisabled;
    } else if (isPrimary) {
        textColor = pal.btnPrimaryText;
    } else {
        textColor = pal.btnUtilText;
    }

    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
    if (!hbmMem) {
        DeleteDC(hdcMem);
        return;
    }
    HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

    RECT rcLocal = { 0, 0, w, h };
    const float s = dpf(1.0f);
    const float shadowReserve = (!m_isDarkMode && m_uiStyle == quickdns::UiStyle::LiquidGlass) ? (1.0f * s) : 0.0f;

    {
        Gdiplus::Graphics g(hdcMem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        paint_child_canvas_bg(g, pDis->hwndItem, w, h, pal, m_isDarkMode, m_uiStyle);

        const float radius = quickdns::ControlRadius(m_uiStyle) * s;
        Gdiplus::RectF btnRc(0.5f, 0.5f, static_cast<float>(w) - 1.0f,
                             static_cast<float>(h) - 1.0f - shadowReserve);

        quickdns::DrawControlSurface(
            g, btnRc, radius, pal, m_isDarkMode, m_uiStyle,
            isPrimary, isHovered, isPressed, isDisabled, hoverVal, s);

        if (hasFocus && !isDisabled) {
            if (isPrimary) {
                // High-contrast inset ring against primary cobalt fill in both dark & light themes
                quickdns::DrawFocusRing(g, pal, btnRc, radius, s);
                float inset = 2.0f * s;
                Gdiplus::RectF innerRc(btnRc.X + inset, btnRc.Y + inset,
                                       btnRc.Width - 2.0f * inset, btnRc.Height - 2.0f * inset);
                if (innerRc.Width > 0.0f && innerRc.Height > 0.0f) {
                    Gdiplus::GraphicsPath innerPath;
                    quickdns::AddRoundedRect(innerPath, innerRc, (std::max)(2.0f, radius - inset));
                    Gdiplus::Pen innerPen(quickdns::ToGdip(pal.btnPrimaryText, 200),
                                          quickdns::UiMetrics::HAIRLINE_PX * s);
                    g.DrawPath(&innerPen, &innerPath);
                }
            } else {
                quickdns::DrawFocusRing(g, pal, btnRc, radius, s);
            }
        }
    }

    wchar_t btnText[128] = {};
    GetWindowTextW(pDis->hwndItem, btnText, static_cast<int>(std::size(btnText)));

    SetBkMode(hdcMem, TRANSPARENT);
    SetTextColor(hdcMem, textColor);
    HFONT hFont = isPrimary ? m_hFontSemibold : m_hFontRegular;
    HGDIOBJ oldFont = SelectObject(hdcMem, hFont);

    RECT rcText = rcLocal;
    if (shadowReserve > 0.0f) {
        rcText.bottom -= static_cast<int>(std::lround(shadowReserve));
    }
    DrawTextW(hdcMem, btnText, -1, &rcText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdcMem, oldFont);
    BitBlt(hdc, rc.left, rc.top, w, h, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
}

void AddProfileDialog::on_save() {
    wchar_t nameBuf[256] = {};
    wchar_t priBuf[128] = {};
    wchar_t secBuf[128] = {};
    wchar_t dohBuf[512] = {};
    wchar_t descBuf[256] = {};

    GetWindowTextW(m_hEditName, nameBuf, static_cast<int>(std::size(nameBuf)));
    GetWindowTextW(m_hEditPri,  priBuf,  static_cast<int>(std::size(priBuf)));
    GetWindowTextW(m_hEditSec,  secBuf,  static_cast<int>(std::size(secBuf)));
    GetWindowTextW(m_hEditDoh,  dohBuf,  static_cast<int>(std::size(dohBuf)));
    GetWindowTextW(m_hEditDesc, descBuf, static_cast<int>(std::size(descBuf)));

    std::wstring nameStr = nameBuf;
    std::wstring priStr  = priBuf;
    std::wstring secStr  = secBuf;
    std::wstring dohStr  = dohBuf;
    std::wstring descStr = descBuf;

    auto trim = [](std::wstring& s) {
        while (!s.empty() && std::iswspace(static_cast<wint_t>(s.front()))) s.erase(s.begin());
        while (!s.empty() && std::iswspace(static_cast<wint_t>(s.back()))) s.pop_back();
    };
    trim(nameStr);
    trim(priStr);
    trim(secStr);
    trim(dohStr);
    trim(descStr);

    m_fieldErrors.fill(false);

    if (nameStr.empty()) {
        m_fieldErrors[static_cast<size_t>(FieldIndex::Name)] = true;
        invalidate_field_box(static_cast<size_t>(FieldIndex::Name));
        MessageBoxW(m_hWnd, L"Введите название профиля.", L"Проверка профиля", MB_OK | MB_ICONWARNING);
        SetFocus(m_hEditName);
        return;
    }

    if (priStr.empty() || !quickdns::DnsManager::is_valid_ipv4(priStr)) {
        m_fieldErrors[static_cast<size_t>(FieldIndex::PrimaryIpv4)] = true;
        invalidate_field_box(static_cast<size_t>(FieldIndex::PrimaryIpv4));
        MessageBoxW(m_hWnd, L"Укажите корректный основной IPv4-адрес (например, 194.87.196.13 или 94.140.14.14).", L"Некорректный адрес", MB_OK | MB_ICONWARNING);
        SetFocus(m_hEditPri);
        return;
    }

    if (!secStr.empty() && !quickdns::DnsManager::is_valid_ipv4(secStr)) {
        m_fieldErrors[static_cast<size_t>(FieldIndex::SecondaryIpv4)] = true;
        invalidate_field_box(static_cast<size_t>(FieldIndex::SecondaryIpv4));
        MessageBoxW(m_hWnd, L"Резервный адрес должен быть корректным IPv4-адресом (или оставьте поле пустым).", L"Некорректный адрес", MB_OK | MB_ICONWARNING);
        SetFocus(m_hEditSec);
        return;
    }

    if (!dohStr.empty() && !quickdns::DnsManager::is_valid_doh_template(dohStr)) {
        m_fieldErrors[static_cast<size_t>(FieldIndex::DohTemplate)] = true;
        invalidate_field_box(static_cast<size_t>(FieldIndex::DohTemplate));
        MessageBoxW(m_hWnd, L"Шаблон DoH должен начинаться с https:// и содержать корректный адрес.", L"Проверка профиля", MB_OK | MB_ICONWARNING);
        SetFocus(m_hEditDoh);
        return;
    }

    if (secStr == priStr) {
        secStr.clear();
    }

    static std::atomic<uint64_t> s_idSeq{1};
    uint64_t seq = s_idSeq.fetch_add(1, std::memory_order_relaxed);

    DnsProfile profile;
    profile.id = "custom_" + std::to_string(GetTickCount64()) + "_" + std::to_string(seq);
    profile.name = wide_to_utf8(nameStr);
    profile.primary_ipv4 = wide_to_utf8(priStr);
    profile.secondary_ipv4 = wide_to_utf8(secStr);
    profile.doh_template = wide_to_utf8(dohStr);
    profile.is_smart_dns = m_isSmartDns;
    if (descStr.empty()) {
        profile.description = m_isSmartDns
            ? ("Пользовательский SmartDNS: " + profile.primary_ipv4)
            : ("Пользовательский DNS: " + profile.primary_ipv4);
    } else {
        profile.description = wide_to_utf8(descStr);
    }
    if (!profile.primary_ipv4.empty()) {
        profile.ip_pool.push_back(profile.primary_ipv4);
    }
    if (!profile.secondary_ipv4.empty() && profile.secondary_ipv4 != profile.primary_ipv4) {
        profile.ip_pool.push_back(profile.secondary_ipv4);
    }
    profile.is_builtin = false;
    profile.is_dhcp = false;

    m_result = std::move(profile);
    m_finished = true;
}

void AddProfileDialog::on_cancel() {
    m_result = std::nullopt;
    m_finished = true;
}

LRESULT CALLBACK AddProfileDialog::dialog_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    AddProfileDialog* pThis = nullptr;
    if (uMsg == WM_NCCREATE) {
        auto* pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
        pThis = reinterpret_cast<AddProfileDialog*>(pCreate->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
        pThis->m_hWnd = hWnd;
    } else {
        pThis = reinterpret_cast<AddProfileDialog*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->handle_message(hWnd, uMsg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT AddProfileDialog::handle_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case DM_GETDEFID:
        return MAKELONG(IDC_BTN_SAVE_PROFILE, DC_HASDEFID);

    case DM_SETDEFID:
        return TRUE;

    case WM_GETMINMAXINFO: {
        auto* pMMI = reinterpret_cast<MINMAXINFO*>(lParam);
        RECT rcMin = { 0, 0, MulDiv(DIALOG_MIN_CLIENT_W, static_cast<int>(m_dpi), 96),
                             MulDiv(DIALOG_MIN_CLIENT_H, static_cast<int>(m_dpi), 96) };
        adjust_window_rect_for_dpi(&rcMin, static_cast<DWORD>(GetWindowLongW(hWnd, GWL_STYLE)),
                                   FALSE, static_cast<DWORD>(GetWindowLongW(hWnd, GWL_EXSTYLE)), m_dpi);
        int minW = rcMin.right - rcMin.left;
        int minH = rcMin.bottom - rcMin.top;
        RECT rcWork = get_monitor_work_area(hWnd);
        int workW = rcWork.right - rcWork.left;
        int workH = rcWork.bottom - rcWork.top;
        if (workW > 0) minW = std::min(minW, workW);
        if (workH > 0) minH = std::min(minH, workH);
        pMMI->ptMinTrackSize.x = minW;
        pMMI->ptMinTrackSize.y = minH;
        return 0;
    }

    case WM_DPICHANGED: {
        m_dpi = HIWORD(wParam);
        const auto* pSuggested = reinterpret_cast<const RECT*>(lParam);
        if (pSuggested) {
            RECT rcWork = get_monitor_work_area(hWnd);
            int sugW = std::min(static_cast<int>(pSuggested->right - pSuggested->left), static_cast<int>(rcWork.right - rcWork.left));
            int sugH = std::min(static_cast<int>(pSuggested->bottom - pSuggested->top), static_cast<int>(rcWork.bottom - rcWork.top));
            int sugX = std::clamp(static_cast<int>(pSuggested->left), static_cast<int>(rcWork.left), std::max(static_cast<int>(rcWork.left), static_cast<int>(rcWork.right) - sugW));
            int sugY = std::clamp(static_cast<int>(pSuggested->top), static_cast<int>(rcWork.top), std::max(static_cast<int>(rcWork.top), static_cast<int>(rcWork.bottom) - sugH));
            SetWindowPos(hWnd, nullptr, sugX, sugY, sugW, sugH, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        reposition_controls();
        return 0;
    }

    case WM_SIZE: {
        if (wParam != SIZE_MINIMIZED) {
            reposition_controls();
        }
        return 0;
    }

    case WM_SETCURSOR: {
        if (reinterpret_cast<HWND>(wParam) == hWnd && LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hWnd, &pt);
            for (const auto& rcBox : m_fieldRects) {
                if (PtInRect(&rcBox, pt)) {
                    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                    return TRUE;
                }
            }
            if (PtInRect(&m_smartCardRect, pt)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        break;
    }

    case WM_MOUSEMOVE: {
        if (!m_trackingMouseLeave) {
            m_trackingMouseLeave = true;
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hWnd;
            TrackMouseEvent(&tme);
        }
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int newHovered = -1;
        for (size_t i = 0; i < m_fieldRects.size(); ++i) {
            if (PtInRect(&m_fieldRects[i], pt)) {
                newHovered = static_cast<int>(i);
                break;
            }
        }
        if (newHovered != m_hoveredContainerField) {
            int prev = m_hoveredContainerField;
            m_hoveredContainerField = newHovered;
            if (prev >= 0) invalidate_field_box(static_cast<size_t>(prev));
            if (newHovered >= 0) invalidate_field_box(static_cast<size_t>(newHovered));
        }
        break;
    }

    case WM_MOUSELEAVE: {
        m_trackingMouseLeave = false;
        if (m_hoveredContainerField >= 0) {
            int prev = m_hoveredContainerField;
            m_hoveredContainerField = -1;
            invalidate_field_box(static_cast<size_t>(prev));
        }
        break;
    }

    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        HWND edits[] = { m_hEditName, m_hEditPri, m_hEditSec, m_hEditDoh, m_hEditDesc };
        for (size_t i = 0; i < m_fieldRects.size(); ++i) {
            if (PtInRect(&m_fieldRects[i], pt)) {
                if (edits[i] && IsWindow(edits[i])) {
                    SetFocus(edits[i]);
                }
                return 0;
            }
        }
        if (PtInRect(&m_smartCardRect, pt)) {
            if (m_hCheckSmartDns && IsWindow(m_hCheckSmartDns)) {
                SetFocus(m_hCheckSmartDns);
            }
            toggle_smart_dns();
            return 0;
        }
        break;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc{};
        GetClientRect(hWnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w <= 0 || h <= 0) {
            EndPaint(hWnd, &ps);
            return 0;
        }

        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
        if (!hbmMem) {
            DeleteDC(hdcMem);
            EndPaint(hWnd, &ps);
            return 0;
        }
        HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

        const auto pal = quickdns::GetPalette(m_isDarkMode, m_uiStyle);

        {
            using M = quickdns::UiMetrics;

            Gdiplus::Graphics g(hdcMem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            quickdns::PaintWindowCanvas(g, rc, pal, m_isDarkMode, m_uiStyle);

            LayoutMetrics lm = compute_layout(w, h);
            const float s = lm.scale;

            auto fontHeader    = quickdns::create_ui_semibold_font(static_cast<float>(M::FONT_TITLE) * s);
            auto fontSmall     = quickdns::create_ui_font(static_cast<float>(M::FONT_SMALL) * s);
            auto fontMonoSmall = quickdns::create_mono_font(static_cast<float>(M::FONT_SMALL) * s);

            Gdiplus::SolidBrush textPriBr(quickdns::ToGdip(pal.textPrimary));
            Gdiplus::SolidBrush textSecBr(quickdns::ToGdip(pal.textSecondary));
            Gdiplus::SolidBrush textMutedBr(quickdns::ToGdip(pal.textMuted));

            Gdiplus::Pen hairlinePen(quickdns::HairlineGdipColor(pal), M::HAIRLINE_PX * s);

            // 1. Top Header (Title + Calm Subtitle + Hairline Divider)
            g.DrawString(HEADER_TITLE_TEXT, -1, fontHeader.get(),
                Gdiplus::PointF(static_cast<float>(lm.marginX), static_cast<float>(lm.headerTitleY)), &textPriBr);

            Gdiplus::StringFormat sfSingle;
            sfSingle.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            sfSingle.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

            g.DrawString(HEADER_SUB_TEXT, -1, fontSmall.get(),
                Gdiplus::RectF(static_cast<float>(lm.marginX), static_cast<float>(lm.headerSubY),
                               static_cast<float>(lm.contentW), static_cast<float>(lm.headerSubH)),
                &sfSingle, &textSecBr);

            g.DrawLine(&hairlinePen,
                static_cast<float>(lm.marginX), static_cast<float>(lm.headerSepY) + 0.5f,
                static_cast<float>(lm.marginX + lm.contentW), static_cast<float>(lm.headerSepY) + 0.5f);

            // 2. Main Configuration Card
            Gdiplus::RectF mainCardRc(
                static_cast<float>(lm.marginX) + 0.5f,
                static_cast<float>(lm.cardTop) + 0.5f,
                static_cast<float>(lm.contentW) - 1.0f,
                static_cast<float>(lm.cardH) - 1.0f);
            quickdns::DrawSurfaceCard(
                g, mainCardRc, quickdns::CardRadius(m_uiStyle) * s,
                pal, m_isDarkMode, m_uiStyle, /*elevated=*/false, s);

            // Inner horizontal hairline dividing IPv4 addresses from DoH & Description
            g.DrawLine(&hairlinePen,
                static_cast<float>(lm.innerX), static_cast<float>(lm.cardInnerSepY) + 0.5f,
                static_cast<float>(lm.innerX + lm.innerW), static_cast<float>(lm.cardInnerSepY) + 0.5f);

            Gdiplus::SolidBrush inputBgBr(quickdns::ToGdip(pal.surfaceRaised));
            Gdiplus::StringFormat sfRight;
            sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
            sfRight.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            sfRight.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

            const float inputRadius = quickdns::ControlRadius(m_uiStyle) * s;

            auto drawInputBox = [&](FieldIndex idx, const wchar_t* label, const wchar_t* optionalHint) {
                const size_t i = static_cast<size_t>(idx);
                const RECT& box = m_fieldRects[i];
                const float bx = static_cast<float>(box.left);
                const float by = static_cast<float>(box.top);
                const float bw = static_cast<float>(box.right - box.left);
                const float bh = static_cast<float>(box.bottom - box.top);

                // Strictly aligned to bx (0px nudge)
                const float lblY = by - static_cast<float>(lm.labelOffsetY);
                g.DrawString(label, -1, fontSmall.get(), Gdiplus::PointF(bx, lblY), &textSecBr);

                if (optionalHint && optionalHint[0] != L'\0') {
                    Gdiplus::RectF lblBounds;
                    g.MeasureString(label, -1, fontSmall.get(), Gdiplus::PointF(0.0f, 0.0f), &lblBounds);
                    float hintLeft = bx + lblBounds.Width + static_cast<float>(M::ITEM_GAP) * s;
                    float hintW = (bx + bw) - hintLeft;
                    if (hintW > 40.0f * s) {
                        g.DrawString(optionalHint, -1, fontSmall.get(),
                            Gdiplus::RectF(hintLeft, lblY, hintW, static_cast<float>(M::LABEL_H) * s),
                            &sfRight, &textMutedBr);
                    }
                }

                const bool isFocused = m_fieldFocused[i];
                const bool isHovered = m_fieldEditHovered[i] || (m_hoveredContainerField == static_cast<int>(i));
                const bool hasError  = m_fieldErrors[i];

                Gdiplus::RectF rcInput(bx + 0.5f, by + 0.5f, bw - 1.0f, bh - 1.0f);
                Gdiplus::GraphicsPath inputPath;
                quickdns::AddRoundedRect(inputPath, rcInput, inputRadius);
                // Opaque pal.surfaceRaised fill matches WM_CTLCOLOREDIT so EDIT child has zero seams
                g.FillPath(&inputBgBr, &inputPath);

                if (m_uiStyle == quickdns::UiStyle::LiquidGlass) {
                    // Subtle optical top-edge rim highlight kept strictly in the 8px padding above the EDIT rect
                    Gdiplus::GraphicsState st = g.Save();
                    g.SetClip(&inputPath, Gdiplus::CombineModeIntersect);
                    const float rimClipH = std::max(3.0f, 3.0f * s);
                    g.SetClip(Gdiplus::RectF(rcInput.X, rcInput.Y, rcInput.Width, rimClipH), Gdiplus::CombineModeIntersect);
                    const float inset = 0.75f * s;
                    Gdiplus::RectF innerRc(rcInput.X + inset, rcInput.Y + inset,
                                           rcInput.Width - 2.0f * inset, rcInput.Height - 2.0f * inset);
                    if (innerRc.Width > 2.0f && innerRc.Height > 2.0f) {
                        Gdiplus::GraphicsPath innerPath;
                        quickdns::AddRoundedRect(innerPath, innerRc, (std::max)(2.0f, inputRadius - inset));
                        Gdiplus::Pen rimHiPen(
                            Gdiplus::Color(m_isDarkMode ? (isHovered ? 38 : 24) : (isHovered ? 190 : 155), 255, 255, 255),
                            M::HAIRLINE_PX * s);
                        g.DrawPath(&rimHiPen, &innerPath);
                    }
                    g.Restore(st);
                }

                if (hasError) {
                    Gdiplus::Pen errPen(quickdns::ToGdip(pal.accentRed), M::FOCUS_RING_PX * s);
                    g.DrawPath(&errPen, &inputPath);
                } else {
                    if (m_uiStyle == quickdns::UiStyle::LiquidGlass) {
                        Gdiplus::Pen glassBorderPen(
                            quickdns::ToGdip(pal.hairline, static_cast<BYTE>(isHovered ? 235 : 185)),
                            M::HAIRLINE_PX * s);
                        g.DrawPath(&glassBorderPen, &inputPath);
                    } else {
                        BYTE alpha = isHovered ? 40 : quickdns::HAIRLINE_ALPHA;
                        Gdiplus::Pen borderPen(quickdns::HairlineGdipColor(pal, alpha), M::HAIRLINE_PX * s);
                        g.DrawPath(&borderPen, &inputPath);
                    }
                    if (isFocused) {
                        quickdns::DrawFocusRing(g, pal, rcInput, inputRadius, s);
                    }
                }
            };

            drawInputBox(FieldIndex::Name,          L"Название профиля",           L"");
            drawInputBox(FieldIndex::PrimaryIpv4,   L"Основной IPv4",              L"");
            drawInputBox(FieldIndex::SecondaryIpv4, L"Резервный IPv4",             L"Необязательно");
            drawInputBox(FieldIndex::DohTemplate,   L"Шаблон DNS over HTTPS (DoH)", L"Необязательно \u00B7 Windows 11 и новее");
            drawInputBox(FieldIndex::Description,   L"Описание",                   L"Необязательно");

            // 3. Footer Hairline + Keycap Shortcuts
            g.DrawLine(&hairlinePen,
                static_cast<float>(lm.marginX), static_cast<float>(lm.footerSepY) + 0.5f,
                static_cast<float>(lm.marginX + lm.contentW), static_cast<float>(lm.footerSepY) + 0.5f);

            const int saveX      = lm.marginX + lm.contentW - lm.btnSaveW;
            const int cancelX    = saveX - lm.btnGap - lm.btnCancelW;
            const int availHintW = cancelX - lm.marginX - static_cast<int>(static_cast<float>(M::GROUP_GAP) * s);
            if (availHintW >= static_cast<int>(212.0f * s)) {
                Gdiplus::StringFormat sfCapCenter(Gdiplus::StringFormat::GenericTypographic());
                sfCapCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
                sfCapCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                Gdiplus::StringFormat sfVCenter;
                sfVCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                sfVCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                Gdiplus::SolidBrush capFillBr(quickdns::ToGdip(pal.surfaceRaised));
                Gdiplus::Pen capBorderPen(quickdns::HairlineGdipColor(pal, 28), M::HAIRLINE_PX * s);

                const float capH      = static_cast<float>(M::SPACE_20) * s;
                const float capY      = static_cast<float>(lm.yButtons) + (static_cast<float>(lm.btnH) - capH) * 0.5f;
                const float capRadius = quickdns::TagRadius(m_uiStyle) * s;

                auto drawKeycapHint = [&](float curX, const wchar_t* keyTxt, const wchar_t* descTxt) -> float {
                    Gdiplus::RectF keyBounds;
                    g.MeasureString(keyTxt, -1, fontMonoSmall.get(), Gdiplus::PointF(0.0f, 0.0f), &sfCapCenter, &keyBounds);
                    float capW = std::max(28.0f * s, std::ceil(keyBounds.Width) + static_cast<float>(M::SPACE_12) * s);

                    Gdiplus::RectF capRc(curX + 0.5f, capY + 0.5f, capW - 1.0f, capH - 1.0f);
                    if (m_uiStyle == quickdns::UiStyle::LiquidGlass) {
                        quickdns::DrawControlSurface(
                            g, capRc, capRadius, pal, m_isDarkMode, m_uiStyle,
                            /*isPrimary=*/false, /*isHovered=*/false, /*isPressed=*/false,
                            /*isDisabled=*/false, /*hoverT=*/0.0f, s);
                    } else {
                        Gdiplus::GraphicsPath capPath;
                        quickdns::AddRoundedRect(capPath, capRc, capRadius);
                        g.FillPath(&capFillBr, &capPath);
                        g.DrawPath(&capBorderPen, &capPath);
                    }
                    g.DrawString(keyTxt, -1, fontMonoSmall.get(), capRc, &sfCapCenter, &textSecBr);

                    float lblX = curX + capW + static_cast<float>(M::ITEM_GAP) * s;
                    Gdiplus::RectF descBounds;
                    g.MeasureString(descTxt, -1, fontSmall.get(), Gdiplus::PointF(0.0f, 0.0f), &descBounds);
                    float lblW = std::ceil(descBounds.Width) + 4.0f * s;

                    g.DrawString(descTxt, -1, fontSmall.get(),
                        Gdiplus::RectF(lblX, static_cast<float>(lm.yButtons), lblW, static_cast<float>(lm.btnH)),
                        &sfVCenter, &textMutedBr);

                    return lblX + lblW + static_cast<float>(M::SPACE_12) * s;
                };

                float nextX = drawKeycapHint(static_cast<float>(lm.marginX), L"Enter", L"сохранить");
                if (nextX + 84.0f * s <= static_cast<float>(cancelX - static_cast<int>(static_cast<float>(M::SPACE_12) * s))) {
                    drawKeycapHint(nextX, L"Esc", L"отмена");
                }
            }
        }

        BitBlt(hdc, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, oldBmp);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (code == EN_CHANGE) {
            int errIdx = -1;
            if (id == IDC_EDIT_NAME)     errIdx = static_cast<int>(FieldIndex::Name);
            if (id == IDC_EDIT_PRI_IPV4) errIdx = static_cast<int>(FieldIndex::PrimaryIpv4);
            if (id == IDC_EDIT_SEC_IPV4) errIdx = static_cast<int>(FieldIndex::SecondaryIpv4);
            if (id == IDC_EDIT_DOH)      errIdx = static_cast<int>(FieldIndex::DohTemplate);
            if (id == IDC_EDIT_DESC)     errIdx = static_cast<int>(FieldIndex::Description);
            if (errIdx >= 0 && m_fieldErrors[static_cast<size_t>(errIdx)]) {
                m_fieldErrors[static_cast<size_t>(errIdx)] = false;
                invalidate_field_box(static_cast<size_t>(errIdx));
            }
            return 0;
        }

        if (id == IDC_CHECK_SMARTDNS && code == BN_CLICKED) {
            toggle_smart_dns();
            return 0;
        }
        if (id == IDC_BTN_SAVE_PROFILE || id == IDOK) {
            on_save();
            return 0;
        }
        if (id == IDC_BTN_CANCEL_PROFILE || id == IDCANCEL) {
            on_cancel();
            return 0;
        }
        break;
    }

    case WM_DRAWITEM: {
        auto* pDis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if (pDis && pDis->CtlType == ODT_BUTTON) {
            draw_custom_button(pDis);
            return TRUE;
        }
        break;
    }

    case WM_CTLCOLORSTATIC: {
        HDC hdcStatic = reinterpret_cast<HDC>(wParam);
        auto pal = quickdns::GetPalette(m_isDarkMode, m_uiStyle);
        SetTextColor(hdcStatic, pal.textPrimary);
        SetBkMode(hdcStatic, TRANSPARENT);
        return reinterpret_cast<INT_PTR>(m_hbrBg);
    }

    case WM_CTLCOLOREDIT: {
        HDC hdcEdit = reinterpret_cast<HDC>(wParam);
        auto pal = quickdns::GetPalette(m_isDarkMode, m_uiStyle);
        SetBkMode(hdcEdit, OPAQUE);
        SetTextColor(hdcEdit, pal.textPrimary);
        SetBkColor(hdcEdit, pal.surfaceRaised);
        return reinterpret_cast<INT_PTR>(m_hbrInput);
    }

    case WM_CLOSE: {
        on_cancel();
        return 0;
    }

    case WM_NCDESTROY: {
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0);
        m_hWnd = nullptr;
        m_finished = true;
        return 0;
    }

    default:
        break;
    }

    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}
