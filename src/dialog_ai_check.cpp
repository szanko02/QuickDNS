#include "dialog_ai_check.h"
#include "encoding_utils.h"
#include "resource.h"
#include "app_icon.h"
#include "ui_palette.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <sstream>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")
#endif

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

using QuickDns::Encoding::wide_to_utf8;
using QuickDns::Encoding::utf8_to_wide;

namespace {
    constexpr const wchar_t* AI_DIALOG_CLASS_NAME = L"QuickDNS_AiCheckDialogClass";
    constexpr const wchar_t* AI_LIST_CLASS_NAME   = L"QuickDNS_AiCheckListClass";

    constexpr int DIALOG_CLIENT_WIDTH  = 960;
    constexpr int DIALOG_CLIENT_HEIGHT = 620;

    constexpr UINT WM_APP_AI_CHECK_UPDATE = WM_APP + 20;

    constexpr int ROW_HEIGHT_BASE = 52;
    constexpr int ROW_GAP_BASE    = quickdns::UiMetrics::SPACE_4;

    constexpr int HEADER_TITLE_Y  = quickdns::UiMetrics::SPACE_20;                                      // 20
    constexpr int HEADER_TITLE_H  = quickdns::UiMetrics::SPACE_24;                                      // 24
    constexpr int HEADER_META_Y   = HEADER_TITLE_Y + HEADER_TITLE_H + quickdns::UiMetrics::LABEL_GAP;   // 48
    constexpr int HEADER_META_H   = quickdns::UiMetrics::LABEL_H;                                       // 16
    constexpr int VERDICT_CARD_Y  = HEADER_META_Y + HEADER_META_H + quickdns::UiMetrics::SPACE_12;      // 76
    constexpr int VERDICT_CARD_H  = 64;
    constexpr int COL_HEADER_Y    = VERDICT_CARD_Y + VERDICT_CARD_H + quickdns::UiMetrics::GROUP_GAP;   // 156
    constexpr int COL_HEADER_H    = quickdns::UiMetrics::SPACE_24;                                      // 24
    constexpr int LIST_TOP_BASE   = COL_HEADER_Y + COL_HEADER_H + quickdns::UiMetrics::LABEL_GAP;       // 184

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

    static LRESULT CALLBACK AnimatedButtonSubclassProc(
        HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
        UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
    {
        auto* anim = reinterpret_cast<ButtonAnimationState*>(dwRefData);
        if (!anim) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

        switch (uMsg) {
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT && IsWindowEnabled(hWnd)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }
        case WM_ENABLE: {
            anim->hover = 0.0f;
            anim->targetHover = 0.0f;
            anim->isTracking = false;
            anim->isPressed = false;
            KillTimer(hWnd, 3001);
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
                SetTimer(hWnd, 3001, quickdns::UiMetrics::ANIM_TICK_MS, nullptr);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            anim->isTracking = false;
            anim->targetHover = 0.0f;
            SetTimer(hWnd, 3001, quickdns::UiMetrics::ANIM_TICK_MS, nullptr);
            break;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            InvalidateRect(hWnd, nullptr, FALSE);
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
            if (wParam == 3001) {
                anim->hover = quickdns::EaseOutStep(anim->hover, anim->targetHover);
                if (anim->hover == anim->targetHover) {
                    KillTimer(hWnd, 3001);
                }
                InvalidateRect(hWnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_NCDESTROY: {
            KillTimer(hWnd, 3001);
            RemovePropW(hWnd, L"QuickDnsAnim");
            delete anim;
            RemoveWindowSubclass(hWnd, AnimatedButtonSubclassProc, uIdSubclass);
            return 0;
        }
        }

        return DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    // Paints a child control's background to match the parent dialog's canvas
    // gradient (zero seams in LiquidGlass, flat pal.bg in Graphite).
    void paint_child_harmonized_bg(
        Gdiplus::Graphics& g,
        HWND hChild,
        HWND hParent,
        const RECT& rcChild,
        const quickdns::ColorPalette& pal,
        bool isDark,
        quickdns::UiStyle style)
    {
        if (style != quickdns::UiStyle::LiquidGlass ||
            !hChild || !IsWindow(hChild) ||
            !hParent || !IsWindow(hParent)) {
            quickdns::PaintWindowCanvas(g, rcChild, pal, isDark, style);
            return;
        }

        RECT rcParent{};
        GetClientRect(hParent, &rcParent);
        const int parentH = rcParent.bottom - rcParent.top;
        const int childW = rcChild.right - rcChild.left;
        const int childH = rcChild.bottom - rcChild.top;
        if (parentH <= 0 || childW <= 0 || childH <= 0) {
            quickdns::PaintWindowCanvas(g, rcChild, pal, isDark, style);
            return;
        }

        RECT rcMapped = rcChild;
        MapWindowPoints(hChild, hParent, reinterpret_cast<LPPOINT>(&rcMapped), 2);
        const float normTop = static_cast<float>(rcMapped.top) / static_cast<float>(parentH);
        const float normBot = static_cast<float>(rcMapped.bottom) / static_cast<float>(parentH);
        const COLORREF colTop = quickdns::SampleCanvasColor(normTop, pal, isDark, style);
        const COLORREF colBot = quickdns::SampleCanvasColor(normBot, pal, isDark, style);

        const Gdiplus::RectF dst(
            static_cast<float>(rcChild.left),
            static_cast<float>(rcChild.top),
            static_cast<float>(childW),
            static_cast<float>(childH));
        Gdiplus::LinearGradientBrush grad(
            Gdiplus::PointF(dst.X, dst.Y),
            Gdiplus::PointF(dst.X, dst.GetBottom()),
            quickdns::ToGdip(colTop),
            quickdns::ToGdip(colBot));
        grad.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        g.FillRectangle(&grad, dst);
    }
}

namespace quickdns {

int AiCheckDialog::dp(int px) const {
    return MulDiv(px, static_cast<int>(m_dpi), 96);
}

float AiCheckDialog::dpf(float px) const {
    return px * (static_cast<float>(m_dpi) / 96.0f);
}

int AiCheckDialog::get_row_height() const {
    return dp(ROW_HEIGHT_BASE);
}

int AiCheckDialog::get_row_gap() const {
    return dp(ROW_GAP_BASE);
}

int AiCheckDialog::get_row_step() const {
    return get_row_height() + get_row_gap();
}

std::optional<std::string> AiCheckDialog::show(
    HWND hParent,
    HINSTANCE hInstance,
    const std::vector<DnsProfile>& profiles,
    const std::string& currentActiveId,
    bool isDarkMode,
    UiStyle uiStyle)
{
    AiCheckDialog dlg(hParent, hInstance, profiles, currentActiveId, isDarkMode, uiStyle);
    if (!dlg.create_dialog_window()) {
        return std::nullopt;
    }

    if (hParent && IsWindow(hParent)) {
        EnableWindow(hParent, FALSE);
    }

    dlg.start_check();

    MSG msg{};
    BOOL bRet = 1;
    while (!dlg.m_finished && (bRet = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
        if (bRet == -1) {
            break;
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

    dlg.stop_check();

    if (dlg.m_hWnd && IsWindow(dlg.m_hWnd)) {
        DestroyWindow(dlg.m_hWnd);
        dlg.m_hWnd = nullptr;
    }

    return dlg.m_selectedProfileId;
}

AiCheckDialog::AiCheckDialog(
    HWND hParent,
    HINSTANCE hInstance,
    const std::vector<DnsProfile>& profiles,
    const std::string& currentActiveId,
    bool isDarkMode,
    UiStyle uiStyle)
    : m_hParent(hParent)
    , m_hInstance(hInstance)
    , m_isDarkMode(isDarkMode)
    , m_uiStyle(uiStyle)
    , m_currentActiveId(currentActiveId)
{
    m_dpi = query_window_dpi(m_hParent);

    std::vector<DnsProfile> smartProfiles;
    std::vector<DnsProfile> standardProfiles;
    for (const auto& p : profiles) {
        if (p.is_dhcp || p.primary_ipv4.empty()) continue;
        if (p.is_smart_dns) {
            smartProfiles.push_back(p);
        } else {
            standardProfiles.push_back(p);
        }
    }

    auto appendProfile = [&](const DnsProfile& p) {
        AiCheckRowItem item;
        item.profile = p;
        item.result.profile_id = p.id;
        item.result.profile_name = p.name;
        item.result.dns_ip_used = p.primary_ipv4;
        item.result.chatgpt = { AiService::ChatGPT, AiAccessStatus::Checking, "", -1, L"Проверка" };
        item.result.claude  = { AiService::Claude,  AiAccessStatus::Checking, "", -1, L"Проверка" };
        item.result.gemini  = { AiService::Gemini,  AiAccessStatus::Checking, "", -1, L"Проверка" };
        item.result.copilot = { AiService::Copilot, AiAccessStatus::Checking, "", -1, L"Проверка" };
        item.result.available_count = 0;
        item.result.avg_latency_ms = -1;
        item.is_completed = false;
        item.is_best = false;
        m_rows.push_back(std::move(item));
    };

    for (const auto& p : smartProfiles) appendProfile(p);
    for (const auto& p : standardProfiles) appendProfile(p);

    if (m_rows.empty()) {
        m_selectedIndex = -1;
    } else {
        m_selectedIndex = 0;
        for (size_t i = 0; i < m_rows.size(); ++i) {
            if (m_rows[i].profile.id == m_currentActiveId) {
                m_selectedIndex = static_cast<int>(i);
                break;
            }
        }
    }

    m_verdictTitle = L"Проверяем сайты через DNS-профили";
    m_verdictSub = L"Проверено 0 из " + std::to_wstring(m_rows.size()) + L" профилей";

    setup_fonts();
}

AiCheckDialog::~AiCheckDialog() {
    stop_check();

    m_gpMonoScore.reset();
    m_gpMonoSmall.reset();
    m_gpSmall.reset();
    m_gpBodySemibold.reset();
    m_gpHeaderTitle.reset();

    if (m_hFontRegular) DeleteObject(m_hFontRegular);
    if (m_hFontSemibold) DeleteObject(m_hFontSemibold);

    UnregisterClassW(AI_DIALOG_CLASS_NAME, m_hInstance);
    UnregisterClassW(AI_LIST_CLASS_NAME, m_hInstance);
}

void AiCheckDialog::setup_fonts() {
    m_gpMonoScore.reset();
    m_gpMonoSmall.reset();
    m_gpSmall.reset();
    m_gpBodySemibold.reset();
    m_gpHeaderTitle.reset();

    if (m_hFontRegular) { DeleteObject(m_hFontRegular); m_hFontRegular = nullptr; }
    if (m_hFontSemibold) { DeleteObject(m_hFontSemibold); m_hFontSemibold = nullptr; }

    m_hFontRegular = create_ui_hfont(dp(UiMetrics::FONT_BODY), FW_NORMAL);
    m_hFontSemibold = create_ui_hfont(dp(UiMetrics::FONT_BODY), FW_SEMIBOLD);

    m_gpHeaderTitle  = create_ui_semibold_font(dpf(static_cast<float>(UiMetrics::FONT_TITLE)));
    m_gpBodySemibold = create_ui_semibold_font(dpf(static_cast<float>(UiMetrics::FONT_BODY)));
    m_gpSmall        = create_ui_font(dpf(static_cast<float>(UiMetrics::FONT_SMALL)));
    m_gpMonoSmall    = create_mono_font(dpf(static_cast<float>(UiMetrics::FONT_SMALL)));
    m_gpMonoScore    = create_mono_font(dpf(static_cast<float>(UiMetrics::FONT_MONO)));
}

void AiCheckDialog::apply_fonts_to_controls() {
    HWND btns[] = { m_hBtnApply, m_hBtnRecheck, m_hBtnClose };
    for (HWND hBtn : btns) {
        if (hBtn && IsWindow(hBtn)) {
            InvalidateRect(hBtn, nullptr, FALSE);
        }
    }
}

bool AiCheckDialog::create_dialog_window() {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &AiCheckDialog::dialog_proc_thunk;
    wc.hInstance = m_hInstance;
    wc.hIcon = LoadIconW(m_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = AI_DIALOG_CLASS_NAME;
    RegisterClassExW(&wc);

    WNDCLASSEXW lwc = {};
    lwc.cbSize = sizeof(WNDCLASSEXW);
    lwc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    lwc.lpfnWndProc = &AiCheckDialog::list_proc_thunk;
    lwc.hInstance = m_hInstance;
    lwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    lwc.hbrBackground = nullptr;
    lwc.lpszClassName = AI_LIST_CLASS_NAME;
    RegisterClassExW(&lwc);

    DWORD dwStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_VISIBLE;
    DWORD dwExStyle = WS_EX_DLGMODALFRAME;
    RECT wr = { 0, 0, dp(DIALOG_CLIENT_WIDTH), dp(DIALOG_CLIENT_HEIGHT) };
    adjust_window_rect_for_dpi(&wr, dwStyle, FALSE, dwExStyle, m_dpi);
    int winWidth = wr.right - wr.left;
    int winHeight = wr.bottom - wr.top;

    RECT rcWork = get_monitor_work_area(m_hParent);
    int workW = std::max(320, static_cast<int>(rcWork.right - rcWork.left));
    int workH = std::max(260, static_cast<int>(rcWork.bottom - rcWork.top));
    winWidth = std::min(winWidth, workW);
    winHeight = std::min(winHeight, workH);

    int posX = rcWork.left + (workW - winWidth) / 2;
    int posY = rcWork.top + (workH - winHeight) / 2;
    RECT parentRect = {};
    if (m_hParent && IsWindow(m_hParent) && !IsIconic(m_hParent) && IsWindowVisible(m_hParent) &&
        GetWindowRect(m_hParent, &parentRect)) {
        posX = parentRect.left + ((parentRect.right - parentRect.left) - winWidth) / 2;
        posY = parentRect.top + ((parentRect.bottom - parentRect.top) - winHeight) / 2;
    }
    posX = std::clamp(posX, static_cast<int>(rcWork.left), std::max(static_cast<int>(rcWork.left), static_cast<int>(rcWork.right) - winWidth));
    posY = std::clamp(posY, static_cast<int>(rcWork.top), std::max(static_cast<int>(rcWork.top), static_cast<int>(rcWork.bottom) - winHeight));

    m_hWnd = CreateWindowExW(
        dwExStyle,
        AI_DIALOG_CLASS_NAME,
        L"Доступность ИИ-сервисов",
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
    quickdns::inherit_window_icons(m_hWnd, m_hParent);

    UINT actualDpi = query_window_dpi(m_hWnd);
    if (actualDpi != m_dpi) {
        m_dpi = actualDpi;
        setup_fonts();
    }

    apply_theme();
    create_controls();
    return true;
}

void AiCheckDialog::apply_theme() {
    ApplyWindowStyleBackdrop(m_hWnd, m_isDarkMode, m_uiStyle);
}

void AiCheckDialog::create_controls() {
    RECT rcClient = {};
    GetClientRect(m_hWnd, &rcClient);
    int clientWidth = rcClient.right - rcClient.left;
    int clientHeight = rcClient.bottom - rcClient.top;

    int marginX = dp(UiMetrics::MARGIN_DIALOG);
    int contentWidth = std::max(dp(240), clientWidth - (marginX * 2));

    int listTop = dp(LIST_TOP_BASE);
    int bottomButtonsH = dp(UiMetrics::ROW_DEFAULT);
    int listBottomMargin = dp(UiMetrics::SPACE_20);
    int gapBelowList = dp(UiMetrics::GROUP_GAP);
    int listHeight = std::max(dp(100), clientHeight - listTop - bottomButtonsH - listBottomMargin - gapBelowList);

    m_hListWnd = CreateWindowExW(
        0,
        AI_LIST_CLASS_NAME,
        L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        marginX, listTop, contentWidth, listHeight,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LIST_AI_CHECK)), m_hInstance, this
    );

    int curY = listTop + listHeight + gapBelowList;

    int btnApplyW   = dp(184);
    int btnRecheckW = dp(168);
    int btnCloseW   = dp(104);
    int gap         = dp(UiMetrics::ITEM_GAP);

    m_hBtnApply = CreateWindowExW(0, WC_BUTTONW, L"Применить выбранный",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        marginX, curY, btnApplyW, bottomButtonsH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_AI_APPLY)), m_hInstance, nullptr);

    m_hBtnRecheck = CreateWindowExW(0, WC_BUTTONW, L"Проверить заново",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        marginX + btnApplyW + gap, curY, btnRecheckW, bottomButtonsH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_AI_RECHECK)), m_hInstance, nullptr);

    m_hBtnClose = CreateWindowExW(0, WC_BUTTONW, L"Закрыть",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        marginX + contentWidth - btnCloseW, curY, btnCloseW, bottomButtonsH,
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_AI_CLOSE)), m_hInstance, nullptr);

    attach_button_effects(m_hBtnApply, 301);
    attach_button_effects(m_hBtnRecheck, 302);
    attach_button_effects(m_hBtnClose, 303);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_rows.empty() && m_hBtnApply) {
            EnableWindow(m_hBtnApply, FALSE);
        }
    }

    reposition_controls();
}

void AiCheckDialog::reposition_controls() {
    if (!m_hWnd || !IsWindow(m_hWnd)) return;
    RECT rcClient = {};
    GetClientRect(m_hWnd, &rcClient);
    int clientWidth = rcClient.right - rcClient.left;
    int clientHeight = rcClient.bottom - rcClient.top;
    if (clientWidth < 200 || clientHeight < 200) return;

    int marginX = dp(UiMetrics::MARGIN_DIALOG);
    int contentWidth = std::max(dp(200), clientWidth - (marginX * 2));

    int listTop = dp(LIST_TOP_BASE);
    int bottomButtonsH = dp(UiMetrics::ROW_DEFAULT);
    int listBottomMargin = dp(UiMetrics::SPACE_20);
    int gapBelowList = dp(UiMetrics::GROUP_GAP);
    int listHeight = std::max(dp(80), clientHeight - listTop - bottomButtonsH - listBottomMargin - gapBelowList);

    if (m_hListWnd) {
        SetWindowPos(m_hListWnd, nullptr, marginX, listTop, contentWidth, listHeight, SWP_NOZORDER);
    }

    int curY = listTop + listHeight + gapBelowList;
    int btnApplyW   = dp(184);
    int btnRecheckW = dp(168);
    int btnCloseW   = dp(104);
    int gap         = dp(UiMetrics::ITEM_GAP);

    int neededW = btnApplyW + btnRecheckW + btnCloseW + 2 * gap;
    if (neededW > contentWidth && neededW > 0) {
        float ratio = static_cast<float>(std::max(100, contentWidth - 2 * gap)) /
                      static_cast<float>(btnApplyW + btnRecheckW + btnCloseW);
        btnApplyW   = std::max(dp(90), static_cast<int>(btnApplyW * ratio));
        btnRecheckW = std::max(dp(80), static_cast<int>(btnRecheckW * ratio));
        btnCloseW   = std::max(dp(60), static_cast<int>(btnCloseW * ratio));
    }

    if (m_hBtnApply) {
        SetWindowPos(m_hBtnApply, nullptr, marginX, curY, btnApplyW, bottomButtonsH, SWP_NOZORDER);
    }
    if (m_hBtnRecheck) {
        SetWindowPos(m_hBtnRecheck, nullptr, marginX + btnApplyW + gap, curY, btnRecheckW, bottomButtonsH, SWP_NOZORDER);
    }
    if (m_hBtnClose) {
        SetWindowPos(m_hBtnClose, nullptr, marginX + contentWidth - btnCloseW, curY, btnCloseW, bottomButtonsH, SWP_NOZORDER);
    }

    InvalidateRect(m_hWnd, nullptr, FALSE);
    if (m_hListWnd) InvalidateRect(m_hListWnd, nullptr, FALSE);
    if (m_hBtnApply) InvalidateRect(m_hBtnApply, nullptr, FALSE);
    if (m_hBtnRecheck) InvalidateRect(m_hBtnRecheck, nullptr, FALSE);
    if (m_hBtnClose) InvalidateRect(m_hBtnClose, nullptr, FALSE);
}

void AiCheckDialog::start_check() {
    stop_check();

    std::vector<DnsProfile> profilesToCheck;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cancelFlag.store(false, std::memory_order_release);
        m_completedCount = 0;
        m_clientIpFetched = false;
        m_clientIpInfo = {};
        m_bestRowIndex = -1;

        for (auto& row : m_rows) {
            row.is_completed = false;
            row.is_best = false;
            row.result.profile_id = row.profile.id;
            row.result.profile_name = row.profile.name;
            row.result.dns_ip_used = row.profile.primary_ipv4;
            row.result.chatgpt = { AiService::ChatGPT, AiAccessStatus::Checking, "", -1, L"Проверка" };
            row.result.claude  = { AiService::Claude,  AiAccessStatus::Checking, "", -1, L"Проверка" };
            row.result.gemini  = { AiService::Gemini,  AiAccessStatus::Checking, "", -1, L"Проверка" };
            row.result.copilot = { AiService::Copilot, AiAccessStatus::Checking, "", -1, L"Проверка" };
            row.result.available_count = 0;
            row.result.avg_latency_ms = -1;
            profilesToCheck.push_back(row.profile);
        }

        if (profilesToCheck.empty()) {
            m_isChecking.store(false, std::memory_order_release);
            m_verdictTitle = L"Нет профилей DNS для проверки";
            m_verdictSub = L"Добавьте хотя бы один профиль с адресом IPv4";
        } else {
            m_isChecking.store(true, std::memory_order_release);
            m_verdictTitle = L"Проверяем сайты через DNS-профили";
            m_verdictSub = L"Проверено 0 из " + std::to_wstring(m_rows.size()) + L" профилей";
        }
    }

    update_apply_button();
    if (profilesToCheck.empty()) {
        if (m_hWnd && IsWindow(m_hWnd)) InvalidateRect(m_hWnd, nullptr, FALSE);
        return;
    }

    if (m_hBtnRecheck && IsWindow(m_hBtnRecheck)) {
        EnableWindow(m_hBtnRecheck, FALSE);
        SetWindowTextW(m_hBtnRecheck, L"Идет проверка");
        InvalidateRect(m_hBtnRecheck, nullptr, FALSE);
    }

    if (m_hWnd && IsWindow(m_hWnd)) {
        InvalidateRect(m_hWnd, nullptr, FALSE);
    }
    if (m_hListWnd && IsWindow(m_hListWnd)) {
        InvalidateRect(m_hListWnd, nullptr, FALSE);
    }

    HWND hWnd = m_hWnd;
    m_checkThread = std::thread([this, hWnd, profilesToCheck]() {
        ClientIpInfo ipInfo = AiChecker::get_client_ip_info(2500, &m_cancelFlag);
        if (m_cancelFlag.load(std::memory_order_acquire)) {
            m_isChecking.store(false, std::memory_order_release);
            return;
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_clientIpInfo = ipInfo;
            m_clientIpFetched = true;
        }
        if (!m_cancelFlag.load(std::memory_order_acquire) && hWnd && IsWindow(hWnd)) {
            PostMessageW(hWnd, WM_APP_AI_CHECK_UPDATE, 0, -1);
        }

        AiChecker::check_profiles(
            profilesToCheck,
            ipInfo.country_code,
            &m_cancelFlag,
            [this, hWnd](size_t idx, const ProfileAiCheckResult& res) {
                if (m_cancelFlag.load(std::memory_order_acquire)) return;
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_rows[idx].result = res;
                    m_rows[idx].is_completed = true;
                    m_completedCount++;
                    update_best_verdict_locked();
                }
                if (!m_cancelFlag.load(std::memory_order_acquire) && hWnd && IsWindow(hWnd)) {
                    PostMessageW(hWnd, WM_APP_AI_CHECK_UPDATE, 0, static_cast<LPARAM>(idx));
                }
            }
        );

        if (m_cancelFlag.load(std::memory_order_acquire)) {
            m_isChecking.store(false, std::memory_order_release);
            return;
        }

        if (!m_cancelFlag.load(std::memory_order_acquire) && hWnd && IsWindow(hWnd)) {
            PostMessageW(hWnd, WM_APP_AI_CHECK_UPDATE, 1, 0);
        }
    });
}

void AiCheckDialog::stop_check() {
    m_cancelFlag.store(true, std::memory_order_release);
    if (m_checkThread.joinable()) {
        m_checkThread.join();
    }
    m_isChecking.store(false, std::memory_order_release);
}

void AiCheckDialog::sort_rows_locked() {
    std::string preservedId;
    if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_rows.size())) {
        preservedId = m_rows[static_cast<size_t>(m_selectedIndex)].profile.id;
    }

    std::stable_sort(m_rows.begin(), m_rows.end(), [](const AiCheckRowItem& a, const AiCheckRowItem& b) {
        return AiChecker::ranks_before(a.result, b.result);
    });

    if (!m_userChangedSelection && !m_rows.empty() && m_rows[0].result.available_count > 0) {
        m_selectedIndex = 0;
    } else if (!preservedId.empty()) {
        for (size_t i = 0; i < m_rows.size(); ++i) {
            if (m_rows[i].profile.id == preservedId) {
                m_selectedIndex = static_cast<int>(i);
                break;
            }
        }
    }
}

void AiCheckDialog::update_best_verdict_locked() {
    int bestIdx = -1;
    for (size_t i = 0; i < m_rows.size(); ++i) {
        auto& row = m_rows[i];
        row.is_best = false;
        if (!row.is_completed || row.result.available_count == 0) continue;
        if (bestIdx < 0 || AiChecker::ranks_before(row.result, m_rows[bestIdx].result))
            bestIdx = static_cast<int>(i);
    }

    m_bestRowIndex = bestIdx;
    if (m_bestRowIndex >= 0 && m_bestRowIndex < static_cast<int>(m_rows.size())) {
        m_rows[static_cast<size_t>(m_bestRowIndex)].is_best = true;
        const auto& bestRow = m_rows[static_cast<size_t>(m_bestRowIndex)];
        std::wstringstream ss;
        ss << L"Лучший профиль: " << utf8_to_wide(bestRow.profile.name)
           << L" \u2014 " << bestRow.result.available_count << L"/4";
        if (bestRow.result.avg_latency_ms > 0) {
            ss << L", ср. " << bestRow.result.avg_latency_ms << L" мс";
        }
        m_verdictTitle = ss.str();
    } else if (!m_isChecking.load(std::memory_order_acquire)) {
        m_verdictTitle = L"Доступ к сайтам не подтверждён (0/4)";
    } else {
        m_verdictTitle = L"Проверяем сайты через DNS-профили";
    }

    if (m_isChecking.load(std::memory_order_acquire)) {
        m_verdictSub = L"Проверено " + std::to_wstring(m_completedCount) + L" из " +
                       std::to_wstring(m_rows.size()) + L" профилей";
    } else if (m_bestRowIndex >= 0) {
        m_verdictSub = L"Проверено профилей: " + std::to_wstring(m_rows.size()) +
                       L" \u00B7 среднее время ответа сайта без учёта DNS";
    } else {
        m_verdictSub = L"Проверено профилей: " + std::to_wstring(m_rows.size()) +
                       L" \u00B7 смотрите причины в таблице";
    }
}

bool AiCheckDialog::can_apply_locked() const {
    return (!m_isChecking.load(std::memory_order_acquire) || m_userChangedSelection) &&
           m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_rows.size()) &&
           m_rows[m_selectedIndex].is_completed && m_rows[m_selectedIndex].result.available_count > 0;
}

void AiCheckDialog::update_apply_button() {
    bool enabled;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        enabled = can_apply_locked();
    }
    if (m_hBtnApply) EnableWindow(m_hBtnApply, enabled);
}

void AiCheckDialog::on_apply() {
    bool applied = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (can_apply_locked()) {
            m_selectedProfileId = m_rows[static_cast<size_t>(m_selectedIndex)].profile.id;
            m_finished = true;
            applied = true;
        }
    }
    if (applied) {
        m_cancelFlag.store(true, std::memory_order_release);
        if (m_hWnd && IsWindow(m_hWnd)) {
            ShowWindow(m_hWnd, SW_HIDE);
        }
    }
}

void AiCheckDialog::on_recheck() {
    if (m_isChecking.load(std::memory_order_acquire)) return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_userChangedSelection = false;
    }
    start_check();
}

void AiCheckDialog::on_close() {
    m_cancelFlag.store(true, std::memory_order_release);
    if (m_hWnd && IsWindow(m_hWnd)) {
        ShowWindow(m_hWnd, SW_HIDE);
    }
    m_finished = true;
}

void AiCheckDialog::attach_button_effects(HWND hBtn, UINT_PTR subclassId) {
    if (!hBtn) return;
    auto* anim = new ButtonAnimationState();
    SetPropW(hBtn, L"QuickDnsAnim", reinterpret_cast<HANDLE>(anim));
    SetWindowSubclass(hBtn, AnimatedButtonSubclassProc, subclassId, reinterpret_cast<DWORD_PTR>(anim));
}

AiCheckDialog::ColumnLayout AiCheckDialog::compute_columns(int itemWidth) const {
    ColumnLayout c{};
    const float w = static_cast<float>(itemWidth);
    const float profileColW = std::max(dpf(240.0f), w * 0.32f);
    const float totalColW = dpf(100.0f);
    const float svcGap = dpf(static_cast<float>(UiMetrics::SPACE_12));
    const float svcAreaW = std::max(dpf(192.0f), w - profileColW - totalColW - svcGap);

    c.dotCenterX   = dpf(static_cast<float>(UiMetrics::SPACE_16));
    c.profileLeft  = dpf(static_cast<float>(UiMetrics::SPACE_32));
    c.profileRight = profileColW - dpf(static_cast<float>(UiMetrics::SPACE_12));
    c.svcStart     = profileColW;
    c.svcWidth     = svcAreaW / 4.0f;
    c.totalLeft    = w - totalColW;
    c.totalRight   = w - dpf(static_cast<float>(UiMetrics::CARD_PAD));
    return c;
}

void AiCheckDialog::draw_custom_button(DRAWITEMSTRUCT* pDis) {
    if (!pDis) return;

    HDC hdc = pDis->hDC;
    RECT rc = pDis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    const int ctlId = pDis->CtlID;

    const bool isPrimary  = (ctlId == IDC_BTN_AI_APPLY);
    const bool isDisabled = (pDis->itemState & ODS_DISABLED) != 0;
    const bool isFocused  = ((pDis->itemState & ODS_FOCUS) != 0 || GetFocus() == pDis->hwndItem) && !isDisabled;

    auto* anim = reinterpret_cast<ButtonAnimationState*>(GetPropW(pDis->hwndItem, L"QuickDnsAnim"));
    const float hoverVal = anim ? anim->hover : 0.0f;
    const bool isHovered = (hoverVal > 0.01f) || (anim && anim->isTracking);
    const bool isPressed = ((pDis->itemState & ODS_SELECTED) != 0) || (anim && anim->isPressed);

    const COLORREF textColor = isDisabled
        ? pal.textDisabled
        : (isPrimary ? pal.btnPrimaryText : pal.btnUtilText);

    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
    if (!hbmMem) {
        DeleteDC(hdcMem);
        return;
    }
    HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

    RECT rcLocal = { 0, 0, w, h };

    {
        Gdiplus::Graphics g(hdcMem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        paint_child_harmonized_bg(g, pDis->hwndItem, m_hWnd, rcLocal, pal, m_isDarkMode, m_uiStyle);

        const float dpiScale = dpf(1.0f);
        const float radius = dpf(ControlRadius(m_uiStyle));
        const Gdiplus::RectF rcBtn(0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);

        DrawControlSurface(
            g, rcBtn, radius, pal, m_isDarkMode, m_uiStyle,
            isPrimary, isHovered, isPressed, isDisabled, hoverVal, dpiScale);

        if (isFocused) {
            DrawFocusRing(g, pal, rcBtn, radius, dpiScale);
            if (isPrimary) {
                const float innerInset = 2.5f * dpiScale;
                Gdiplus::RectF rcInner(
                    rcBtn.X + innerInset,
                    rcBtn.Y + innerInset,
                    rcBtn.Width - 2.0f * innerInset,
                    rcBtn.Height - 2.0f * innerInset);
                if (rcInner.Width > 0.0f && rcInner.Height > 0.0f) {
                    Gdiplus::GraphicsPath innerPath;
                    AddRoundedRect(innerPath, rcInner, std::max(2.0f, radius - innerInset));
                    Gdiplus::Pen innerPen(ToGdip(pal.btnPrimaryText, 210), UiMetrics::HAIRLINE_PX * dpiScale);
                    g.DrawPath(&innerPen, &innerPath);
                }
            }
        }
    }

    wchar_t btnText[128] = {};
    GetWindowTextW(pDis->hwndItem, btnText, 128);

    SetBkMode(hdcMem, TRANSPARENT);
    SetTextColor(hdcMem, textColor);
    HFONT hFont = isPrimary ? m_hFontSemibold : m_hFontRegular;
    HGDIOBJ oldFont = SelectObject(hdcMem, hFont);

    DrawTextW(hdcMem, btnText, -1, &rcLocal, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdcMem, oldFont);
    BitBlt(hdc, rc.left, rc.top, w, h, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
}

void AiCheckDialog::draw_service_cell(
    Gdiplus::Graphics& g,
    const ColorPalette& pal,
    const AiServiceCheckResult& svc,
    float x, float y, float w, float h)
{
    if (!m_gpSmall || !m_gpMonoSmall) return;

    COLORREF dotColRef = pal.textMuted;
    COLORREF textColRef = pal.textMuted;
    const Gdiplus::Font* pFont = m_gpSmall.get();
    std::wstring label;

    switch (svc.status) {
    case AiAccessStatus::Available: {
        dotColRef = pal.accentGreen;
        textColRef = pal.textPrimary;
        if (svc.latency_ms >= 0) {
            pFont = m_gpMonoSmall.get();
            label = std::to_wstring(svc.latency_ms) + L" мс";
        } else {
            label = L"Доступен";
        }
        break;
    }
    case AiAccessStatus::GeoBlocked: {
        dotColRef = pal.accentRed;
        textColRef = pal.textSecondary;
        label = L"Геоблок";
        break;
    }
    case AiAccessStatus::Unstable:
    case AiAccessStatus::Inconclusive: {
        dotColRef = pal.accentAmber;
        textColRef = pal.textSecondary;
        label = svc.detail.empty() ? L"Неясно" : svc.detail;
        break;
    }
    case AiAccessStatus::DnsFailed: {
        dotColRef = pal.accentRed;
        textColRef = pal.textSecondary;
        label = L"Сбой DNS";
        break;
    }
    case AiAccessStatus::Unreachable: {
        dotColRef = pal.accentRed;
        textColRef = pal.textSecondary;
        if (svc.detail.find(L"Тайм-аут") != std::wstring::npos) label = L"Тайм-аут";
        else if (svc.detail.find(L"TLS") != std::wstring::npos) label = L"Сбой TLS";
        else if (svc.detail.find(L"HTTP") != std::wstring::npos) label = L"Нет HTTP";
        else label = L"Нет связи";
        break;
    }
    case AiAccessStatus::Checking:
    case AiAccessStatus::Pending:
    default: {
        dotColRef = pal.textMuted;
        textColRef = pal.textMuted;
        label = L"Проверка";
        break;
    }
    }

    const float dotD = dpf(static_cast<float>(UiMetrics::STATUS_DOT));
    const float dotR = dotD * 0.5f;
    const float dotY = y + h * 0.5f;
    Gdiplus::SolidBrush dotBr(ToGdip(dotColRef));
    g.FillEllipse(&dotBr, x, dotY - dotR, dotD, dotD);

    const float textX = x + dotD + dpf(static_cast<float>(UiMetrics::ITEM_GAP));
    const float textW = std::max(dpf(24.0f), w - (textX - x) - dpf(static_cast<float>(UiMetrics::ITEM_GAP)));
    Gdiplus::RectF rcText(textX, y, textW, h);

    Gdiplus::SolidBrush textBr(ToGdip(textColRef));
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    g.DrawString(label.c_str(), -1, pFont, rcText, &fmt, &textBr);
}

void AiCheckDialog::draw_list_item(
    Gdiplus::Graphics& g,
    size_t rowIdx,
    int y, int width, int height,
    bool isSelected, bool isHovered, bool listFocused)
{
    if (rowIdx >= m_rows.size()) return;
    if (!m_gpBodySemibold || !m_gpSmall || !m_gpMonoSmall || !m_gpMonoScore) return;

    const auto& row = m_rows[rowIdx];
    const auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    const float dpiScale = dpf(1.0f);
    const float rowRadius = dpf(ControlRadius(m_uiStyle));

    const Gdiplus::RectF rcCard(0.5f, static_cast<float>(y) + 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
    DrawSurfaceCard(g, rcCard, rowRadius, pal, m_isDarkMode, m_uiStyle, isSelected, dpiScale);

    if (isSelected || isHovered) {
        Gdiplus::GraphicsPath cardPath;
        AddRoundedRect(cardPath, rcCard, rowRadius);

        if (isSelected) {
            if (m_uiStyle == UiStyle::LiquidGlass) {
                Gdiplus::SolidBrush selTintBr(ToGdip(pal.accentBlue, m_isDarkMode ? 18 : 14));
                g.FillPath(&selTintBr, &cardPath);
            }
            Gdiplus::Pen selPen(ToGdip(pal.accentBlue, m_isDarkMode ? 115 : 130), UiMetrics::HAIRLINE_PX * dpiScale);
            g.DrawPath(&selPen, &cardPath);
        } else if (isHovered) {
            if (m_uiStyle == UiStyle::LiquidGlass) {
                Gdiplus::SolidBrush hoverBr(ToGdip(pal.surfaceHover, m_isDarkMode ? 96 : 110));
                g.FillPath(&hoverBr, &cardPath);
                Gdiplus::Pen hoverPen(ToGdip(pal.hairline, m_isDarkMode ? 170 : 185), UiMetrics::HAIRLINE_PX * dpiScale);
                g.DrawPath(&hoverPen, &cardPath);
            } else {
                const COLORREF hoverCol = BlendOver(pal.surfaceRaised, pal.cardBg, 0.65f);
                Gdiplus::SolidBrush hoverBr(ToGdip(hoverCol));
                Gdiplus::Pen hoverPen(HairlineGdipColor(pal, 30), UiMetrics::HAIRLINE_PX * dpiScale);
                g.FillPath(&hoverBr, &cardPath);
                g.DrawPath(&hoverPen, &cardPath);
            }
        }
    }

    if (isSelected) {
        const float barW = dpf(3.0f);
        const float barPadY = dpf(static_cast<float>(UiMetrics::SPACE_8));
        Gdiplus::GraphicsPath selBarPath;
        AddRoundedRect(selBarPath,
            Gdiplus::RectF(dpf(1.0f), static_cast<float>(y) + barPadY, barW, static_cast<float>(height) - barPadY * 2.0f),
            dpf(1.5f));
        Gdiplus::SolidBrush selBarBr(ToGdip(pal.accentBlue));
        g.FillPath(&selBarBr, &selBarPath);

        if (listFocused) {
            DrawFocusRing(g, pal, rcCard, rowRadius, dpiScale);
        }
    }

    const ColumnLayout cols = compute_columns(width);

    // Signature 6px flat status dot (zero glow halo)
    COLORREF dotColorRef = pal.textMuted;
    if (row.is_completed) {
        if (row.result.available_count == 4) {
            dotColorRef = pal.accentGreen;
        } else if (row.result.available_count >= 1 || row.result.has_uncertain_result()) {
            dotColorRef = pal.accentAmber;
        } else {
            dotColorRef = pal.accentRed;
        }
    }

    const float dotD = dpf(static_cast<float>(UiMetrics::STATUS_DOT));
    const float dotR = dotD * 0.5f;
    const float dotY = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
    Gdiplus::SolidBrush dotBr(ToGdip(dotColorRef));
    g.FillEllipse(&dotBr, cols.dotCenterX - dotR, dotY - dotR, dotD, dotD);

    Gdiplus::SolidBrush textPriBr(ToGdip(pal.textPrimary));
    Gdiplus::SolidBrush textMutedBr(ToGdip(pal.textMuted));

    const bool showActiveTag = (row.profile.id == m_currentActiveId);
    const bool showBestTag   = (row.is_best && row.result.available_count > 0);

    const float tagPadX = dpf(6.0f);
    const float tagGap  = dpf(static_cast<float>(UiMetrics::SPACE_4));
    const float tagH    = dpf(18.0f);
    const float tagRad  = dpf(TagRadius(m_uiStyle));

    auto measureTag = [&](const wchar_t* text) -> float {
        Gdiplus::RectF b{};
        g.MeasureString(text, -1, m_gpSmall.get(), Gdiplus::PointF(0.0f, 0.0f), &b);
        return std::ceil(b.Width) + tagPadX * 2.0f;
    };

    const float activeTagW = showActiveTag ? measureTag(L"Активен") : 0.0f;
    const float bestTagW   = showBestTag ? measureTag(L"Лучший") : 0.0f;

    float tagsReserve = 0.0f;
    if (showActiveTag) tagsReserve += activeTagW + tagGap;
    if (showBestTag)   tagsReserve += bestTagW + tagGap;

    const std::wstring pName = utf8_to_wide(row.profile.name);
    Gdiplus::RectF nameBounds{};
    g.MeasureString(pName.c_str(), -1, m_gpBodySemibold.get(), Gdiplus::PointF(0.0f, 0.0f), &nameBounds);

    const float availNameW = std::max(dpf(64.0f), cols.profileRight - cols.profileLeft - tagsReserve);
    const float drawNameW  = std::min(std::ceil(nameBounds.Width) + dpf(2.0f), availNameW);

    Gdiplus::StringFormat fmtNear;
    fmtNear.SetAlignment(Gdiplus::StringAlignmentNear);
    fmtNear.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmtNear.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmtNear.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const float line1Y = static_cast<float>(y) + dpf(static_cast<float>(UiMetrics::SPACE_8));
    const float line1H = dpf(static_cast<float>(UiMetrics::BODY_LINE_H));
    g.DrawString(pName.c_str(), -1, m_gpBodySemibold.get(),
        Gdiplus::RectF(cols.profileLeft, line1Y, drawNameW, line1H), &fmtNear, &textPriBr);

    auto drawQuietTag = [&](float tx, float tw, const wchar_t* label, COLORREF tintCol, COLORREF fgCol) {
        const float ty = line1Y + (line1H - tagH) * 0.5f;
        Gdiplus::RectF rcTag(tx, ty, tw, tagH);
        Gdiplus::GraphicsPath tp;
        AddRoundedRect(tp, rcTag, tagRad);
        Gdiplus::SolidBrush tb(ToGdip(tintCol, m_isDarkMode ? 28 : 20));
        Gdiplus::Pen tpen(ToGdip(tintCol, 72), UiMetrics::HAIRLINE_PX * dpiScale);
        g.FillPath(&tb, &tp);
        g.DrawPath(&tpen, &tp);

        Gdiplus::SolidBrush ttxt(ToGdip(fgCol));
        Gdiplus::StringFormat fmtTag;
        fmtTag.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmtTag.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmtTag.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        g.DrawString(label, -1, m_gpSmall.get(), rcTag, &fmtTag, &ttxt);
    };

    float tagX = cols.profileLeft + drawNameW + tagGap;
    if (showActiveTag && tagX + activeTagW <= cols.profileRight) {
        drawQuietTag(tagX, activeTagW, L"Активен", pal.accentBlue, pal.accentText);
        tagX += activeTagW + tagGap;
    }
    if (showBestTag && tagX + bestTagW <= cols.profileRight) {
        drawQuietTag(tagX, bestTagW, L"Лучший", pal.accentGreen, pal.accentGreen);
    }

    std::wstring subLine = utf8_to_wide(row.profile.primary_ipv4);
    bool encrypted = false, secondary = false;
    for (const auto* cell : {&row.result.chatgpt, &row.result.claude, &row.result.gemini, &row.result.copilot}) {
        encrypted |= cell->used_encrypted_dns;
        secondary |= cell->used_secondary;
    }
    if (secondary && row.result.dns_ip_used == row.profile.secondary_ipv4)
        subLine = utf8_to_wide(row.profile.secondary_ipv4);
    if (secondary) subLine += L" · резерв";
    if (encrypted) subLine += L" · DoH/TLS";
    if (!secondary && !encrypted && row.profile.is_smart_dns) subLine += L" · SmartDNS";
    const float line2Y = static_cast<float>(y) + dpf(28.0f);
    const float line2H = dpf(static_cast<float>(UiMetrics::LABEL_H));
    g.DrawString(subLine.c_str(), -1, m_gpMonoSmall.get(),
        Gdiplus::RectF(cols.profileLeft, line2Y, std::max(dpf(48.0f), cols.profileRight - cols.profileLeft), line2H),
        &fmtNear, &textMutedBr);

    const float rowY = static_cast<float>(y);
    const float rowH = static_cast<float>(height);
    draw_service_cell(g, pal, row.result.chatgpt, cols.svcStart + 0.0f * cols.svcWidth, rowY, cols.svcWidth, rowH);
    draw_service_cell(g, pal, row.result.claude,  cols.svcStart + 1.0f * cols.svcWidth, rowY, cols.svcWidth, rowH);
    draw_service_cell(g, pal, row.result.gemini,  cols.svcStart + 2.0f * cols.svcWidth, rowY, cols.svcWidth, rowH);
    draw_service_cell(g, pal, row.result.copilot, cols.svcStart + 3.0f * cols.svcWidth, rowY, cols.svcWidth, rowH);

    // Quiet tabular monospace score right-aligned to the "Итог" column
    COLORREF totTextRef = pal.textMuted;
    std::wstring totStr;
    if (!row.is_completed) {
        totTextRef = pal.textMuted;
        totStr = L"\u2014";
    } else if (row.result.available_count == 4) {
        totTextRef = pal.textPrimary;
        totStr = L"4/4";
    } else if (row.result.available_count >= 1) {
        totTextRef = pal.textSecondary;
        totStr = std::to_wstring(row.result.available_count) + L"/4";
    } else {
        totTextRef = pal.textMuted;
        totStr = L"0/4";
    }

    const bool showAverage = row.is_completed && row.result.avg_latency_ms > 0;
    Gdiplus::RectF rcTot(cols.totalLeft, showAverage ? line1Y : rowY,
                         cols.totalRight - cols.totalLeft, showAverage ? line1H : rowH);
    Gdiplus::SolidBrush totTextBr(ToGdip(totTextRef));
    Gdiplus::StringFormat fmtTot;
    fmtTot.SetAlignment(Gdiplus::StringAlignmentFar);
    fmtTot.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmtTot.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    g.DrawString(totStr.c_str(), -1, m_gpMonoScore.get(), rcTot, &fmtTot, &totTextBr);
    if (showAverage) {
        const auto average = std::to_wstring(row.result.avg_latency_ms) + L" мс";
        g.DrawString(average.c_str(), -1, m_gpMonoSmall.get(),
                     Gdiplus::RectF(cols.totalLeft, line2Y, rcTot.Width, line2H), &fmtTot, &textMutedBr);
    }
}

LRESULT CALLBACK AiCheckDialog::dialog_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    AiCheckDialog* pThis = nullptr;
    if (uMsg == WM_NCCREATE) {
        auto* pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
        pThis = reinterpret_cast<AiCheckDialog*>(pCreate->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
        pThis->m_hWnd = hWnd;
    } else {
        pThis = reinterpret_cast<AiCheckDialog*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->handle_message(hWnd, uMsg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT AiCheckDialog::handle_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_GETMINMAXINFO: {
        auto* pMMI = reinterpret_cast<MINMAXINFO*>(lParam);
        RECT rcMin = { 0, 0, dp(820), dp(480) };
        adjust_window_rect_for_dpi(&rcMin, GetWindowLongW(hWnd, GWL_STYLE), FALSE, GetWindowLongW(hWnd, GWL_EXSTYLE), m_dpi);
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
        quickdns::inherit_window_icons(m_hWnd, m_hParent);
        setup_fonts();
        apply_fonts_to_controls();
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

    case WM_MOUSEWHEEL: {
        if (m_hListWnd && IsWindow(m_hListWnd)) {
            return SendMessageW(m_hListWnd, uMsg, wParam, lParam);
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

        auto pal = GetPalette(m_isDarkMode, m_uiStyle);

        Gdiplus::Graphics g(hdcMem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        PaintWindowCanvas(g, rc, pal, m_isDarkMode, m_uiStyle);

        if (m_gpHeaderTitle && m_gpBodySemibold && m_gpSmall && m_gpMonoSmall) {

            const float dpiScale = dpf(1.0f);
            const int marginX = dp(UiMetrics::MARGIN_DIALOG);
            const int contentW = std::max(dp(200), w - (marginX * 2));

            Gdiplus::SolidBrush textPriBr(ToGdip(pal.textPrimary));
            Gdiplus::SolidBrush textSecBr(ToGdip(pal.textSecondary));
            Gdiplus::SolidBrush textMutedBr(ToGdip(pal.textMuted));

            Gdiplus::StringFormat sfNear;
            sfNear.SetAlignment(Gdiplus::StringAlignmentNear);
            sfNear.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sfNear.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            sfNear.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

            g.DrawString(L"Доступность ИИ-сервисов", -1, m_gpHeaderTitle.get(),
                Gdiplus::RectF(static_cast<float>(marginX), dpf(static_cast<float>(HEADER_TITLE_Y)),
                    static_cast<float>(contentW), dpf(static_cast<float>(HEADER_TITLE_H))),
                &sfNear, &textPriBr);

            std::wstring ipSubtitle;
            std::wstring verdictTitle;
            std::wstring verdictSub;
            int completedCnt = 0;
            int totalCnt = 0;
            bool hasBest = false, uncertain = false;
            const bool checking = m_isChecking.load(std::memory_order_acquire);

            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (!m_clientIpFetched) {
                    ipSubtitle = L"Внешний IP: определение \u00B7 Страница и скрипт без входа в аккаунт";
                } else if (m_clientIpInfo.valid && !m_clientIpInfo.ip.empty()) {
                    std::wstring reg = m_clientIpInfo.country_code.empty() ? L"\u2014" : utf8_to_wide(m_clientIpInfo.country_code);
                    ipSubtitle = L"Внешний IP: " + utf8_to_wide(m_clientIpInfo.ip) +
                                 L" (" + reg + L") \u00B7 Страница и скрипт без входа в аккаунт";
                } else {
                    ipSubtitle = L"Внешний IP: не определен \u00B7 Страница и скрипт без входа в аккаунт";
                }
                verdictTitle = m_verdictTitle;
                verdictSub   = m_verdictSub;
                completedCnt = m_completedCount;
                totalCnt     = static_cast<int>(m_rows.size());
                hasBest = m_bestRowIndex >= 0;
                uncertain = !checking && !hasBest && std::any_of(m_rows.begin(), m_rows.end(),
                    [](const auto& row) { return row.result.has_uncertain_result(); });
            }

            g.DrawString(ipSubtitle.c_str(), -1, m_gpMonoSmall.get(),
                Gdiplus::RectF(static_cast<float>(marginX), dpf(static_cast<float>(HEADER_META_Y)),
                    static_cast<float>(contentW), dpf(static_cast<float>(HEADER_META_H))),
                &sfNear, &textMutedBr);

            // Verdict Card (single bright moment: signature 6px status dot + live 4px progress bar)
            const float verdictY = dpf(static_cast<float>(VERDICT_CARD_Y));
            const float verdictH = dpf(static_cast<float>(VERDICT_CARD_H));
            const Gdiplus::RectF rcVerdict(static_cast<float>(marginX) + 0.5f, verdictY + 0.5f,
                static_cast<float>(contentW) - 1.0f, verdictH - 1.0f);
            DrawSurfaceCard(g, rcVerdict, dpf(CardRadius(m_uiStyle)), pal, m_isDarkMode, m_uiStyle, false, dpiScale);

            const float cardPadX = dpf(static_cast<float>(UiMetrics::CARD_PAD));
            const float cardInnerX = static_cast<float>(marginX) + cardPadX;
            const float cardInnerW = std::max(dpf(40.0f), static_cast<float>(contentW) - cardPadX * 2.0f);
            const bool showProgress = (checking && totalCnt > 0);
            const float titleY = verdictY + dpf(showProgress ? static_cast<float>(UiMetrics::SPACE_8) : static_cast<float>(UiMetrics::SPACE_12));
            const float titleH = dpf(static_cast<float>(UiMetrics::BODY_LINE_H));
            const float subY   = titleY + titleH + dpf(static_cast<float>(UiMetrics::LABEL_GAP));
            const float subH   = dpf(static_cast<float>(UiMetrics::LABEL_H));

            COLORREF vDotRef = pal.textMuted;
            if (checking) {
                vDotRef = pal.accentBlue;
            } else if (hasBest) {
                vDotRef = pal.accentGreen;
            } else if (totalCnt > 0) {
                vDotRef = uncertain ? pal.accentAmber : pal.accentRed;
            }
            const float dotD = dpf(static_cast<float>(UiMetrics::STATUS_DOT));
            const float dotR = dotD * 0.5f;
            Gdiplus::SolidBrush vDotBr(ToGdip(vDotRef));
            g.FillEllipse(&vDotBr, cardInnerX, titleY + titleH * 0.5f - dotR, dotD, dotD);

            const float titleTextX = cardInnerX + dotD + dpf(static_cast<float>(UiMetrics::ITEM_GAP));
            g.DrawString(verdictTitle.c_str(), -1, m_gpBodySemibold.get(),
                Gdiplus::RectF(titleTextX, titleY, std::max(dpf(40.0f), cardInnerW - (titleTextX - cardInnerX)), titleH),
                &sfNear, &textPriBr);
            g.DrawString(verdictSub.c_str(), -1, m_gpSmall.get(),
                Gdiplus::RectF(cardInnerX, subY, cardInnerW, subH),
                &sfNear, &textSecBr);

            if (showProgress) {
                const float progY = subY + subH + dpf(static_cast<float>(UiMetrics::LABEL_GAP));
                const float progH = dpf(static_cast<float>(UiMetrics::SPACE_4));
                const float progR = progH * 0.5f;

                Gdiplus::RectF rcTrack(cardInnerX, progY, cardInnerW, progH);
                Gdiplus::GraphicsPath trackPath;
                AddRoundedRect(trackPath, rcTrack, progR);
                Gdiplus::SolidBrush trackBg(HairlineGdipColor(pal, 24));
                g.FillPath(&trackBg, &trackPath);

                const float ratio = std::clamp(static_cast<float>(completedCnt) / static_cast<float>(totalCnt), 0.0f, 1.0f);
                if (ratio > 0.01f) {
                    const float fillW = std::max(dpf(static_cast<float>(UiMetrics::SPACE_8)), cardInnerW * ratio);
                    Gdiplus::RectF rcFill(cardInnerX, progY, fillW, progH);
                    Gdiplus::GraphicsPath fillPath;
                    AddRoundedRect(fillPath, rcFill, progR);
                    Gdiplus::SolidBrush fillBr(ToGdip(pal.accentBlue));
                    g.FillPath(&fillBr, &fillPath);
                }
            }

            // Table Column Header Bar (shared ColumnLayout guarantees exact alignment with list rows)
            const int listH = std::max(dp(80), h - dp(LIST_TOP_BASE) - dp(UiMetrics::ROW_DEFAULT) - dp(UiMetrics::SPACE_20) - dp(UiMetrics::GROUP_GAP));
            const int rowStep = get_row_step();
            const bool needScroll = (totalCnt * rowStep) > listH;
            const int itemW = needScroll ? std::max(dp(200), contentW - dp(UiMetrics::SCROLL_RESERVE)) : contentW;
            const ColumnLayout cols = compute_columns(itemW);

            const float hdrY = dpf(static_cast<float>(COL_HEADER_Y));
            const float hdrH = dpf(static_cast<float>(COL_HEADER_H));
            const float baseLeft = static_cast<float>(marginX);

            g.DrawString(L"Профиль", -1, m_gpSmall.get(),
                Gdiplus::RectF(baseLeft + cols.profileLeft, hdrY, std::max(dpf(40.0f), cols.profileRight - cols.profileLeft), hdrH),
                &sfNear, &textMutedBr);

            g.DrawString(L"ChatGPT", -1, m_gpSmall.get(), Gdiplus::RectF(baseLeft + cols.svcStart + 0.0f * cols.svcWidth, hdrY, cols.svcWidth, hdrH), &sfNear, &textMutedBr);
            g.DrawString(L"Claude",  -1, m_gpSmall.get(), Gdiplus::RectF(baseLeft + cols.svcStart + 1.0f * cols.svcWidth, hdrY, cols.svcWidth, hdrH), &sfNear, &textMutedBr);
            g.DrawString(L"Gemini",  -1, m_gpSmall.get(), Gdiplus::RectF(baseLeft + cols.svcStart + 2.0f * cols.svcWidth, hdrY, cols.svcWidth, hdrH), &sfNear, &textMutedBr);
            g.DrawString(L"Copilot", -1, m_gpSmall.get(), Gdiplus::RectF(baseLeft + cols.svcStart + 3.0f * cols.svcWidth, hdrY, cols.svcWidth, hdrH), &sfNear, &textMutedBr);

            Gdiplus::StringFormat sfFar;
            sfFar.SetAlignment(Gdiplus::StringAlignmentFar);
            sfFar.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sfFar.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            g.DrawString(L"Итог / ср.", -1, m_gpSmall.get(),
                Gdiplus::RectF(baseLeft + cols.totalLeft, hdrY, std::max(dpf(24.0f), cols.totalRight - cols.totalLeft), hdrH),
                &sfFar, &textMutedBr);

            // Quiet hairline separating column headers from the list
            const float divY = hdrY + hdrH;
            Gdiplus::Pen divPen(HairlineGdipColor(pal), UiMetrics::HAIRLINE_PX * dpiScale);
            g.DrawLine(&divPen, baseLeft, divY, baseLeft + static_cast<float>(contentW), divY);
        }

        BitBlt(hdc, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, oldBmp);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_APP_AI_CHECK_UPDATE: {
        if (wParam == 1) {
            // Reorder only on the UI thread, after all result callbacks have finished.
            RECT list{};
            GetClientRect(m_hListWnd, &list);
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_isChecking.store(false, std::memory_order_release);
                sort_rows_locked();
                update_best_verdict_locked();
                const int step = get_row_step();
                const int top = m_selectedIndex * step;
                if (top < m_scrollOffset || top + step > m_scrollOffset + list.bottom)
                    m_scrollOffset = std::max(0, top - static_cast<int>(list.bottom) / 2);
            }
            EnableWindow(m_hBtnRecheck, TRUE);
            SetWindowTextW(m_hBtnRecheck, L"Проверить заново");
            InvalidateRect(m_hBtnRecheck, nullptr, FALSE);
        }
        update_apply_button();
        RECT rcClient = {};
        GetClientRect(hWnd, &rcClient);
        RECT rcHeader = { 0, 0, rcClient.right, dp(LIST_TOP_BASE) };
        InvalidateRect(hWnd, &rcHeader, FALSE);
        if (m_hListWnd && IsWindow(m_hListWnd)) {
            InvalidateRect(m_hListWnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_BTN_AI_APPLY) {
            on_apply();
            return 0;
        }
        if (id == IDC_BTN_AI_RECHECK) {
            on_recheck();
            return 0;
        }
        if (id == IDC_BTN_AI_CLOSE || id == IDCANCEL) {
            on_close();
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

    case WM_CLOSE: {
        on_close();
        return 0;
    }

    case WM_NCDESTROY: {
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0);
        m_hWnd = nullptr;
        m_finished = true;
        return 0;
    }
    }

    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK AiCheckDialog::list_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    AiCheckDialog* pThis = nullptr;
    if (uMsg == WM_NCCREATE) {
        auto* pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
        pThis = reinterpret_cast<AiCheckDialog*>(pCreate->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    } else {
        pThis = reinterpret_cast<AiCheckDialog*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->handle_list_message(hWnd, uMsg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT AiCheckDialog::handle_list_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;

    case WM_SETFOCUS:
    case WM_KILLFOCUS: {
        InvalidateRect(hWnd, nullptr, FALSE);
        return 0;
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

        auto pal = GetPalette(m_isDarkMode, m_uiStyle);

        {
            Gdiplus::Graphics g(hdcMem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            paint_child_harmonized_bg(g, hWnd, m_hWnd, rc, pal, m_isDarkMode, m_uiStyle);

            std::lock_guard<std::mutex> lock(m_mutex);
            int rowHeight = get_row_height();
            int rowStep = get_row_step();
            int totalItems = static_cast<int>(m_rows.size());
            int totalContentHeight = totalItems * rowStep;
            bool needScroll = totalContentHeight > h;
            int maxScroll = needScroll ? (totalContentHeight - h) : 0;
            m_scrollOffset = std::clamp(m_scrollOffset, 0, maxScroll);

            const int scrollBarW = dp(UiMetrics::SCROLL_THUMB);
            const int scrollReserve = dp(UiMetrics::SCROLL_RESERVE);
            const int itemW = needScroll ? std::max(dp(180), w - scrollReserve) : w;
            const bool listFocused = (GetFocus() == hWnd);

            if (totalItems == 0 && m_gpSmall) {
                Gdiplus::SolidBrush emptyBr(ToGdip(pal.textMuted));
                Gdiplus::StringFormat fmtEmpty;
                fmtEmpty.SetAlignment(Gdiplus::StringAlignmentCenter);
                fmtEmpty.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                g.DrawString(L"Нет профилей с адресом IPv4 для проверки", -1, m_gpSmall.get(),
                    Gdiplus::RectF(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)), &fmtEmpty, &emptyBr);
            }

            for (int i = 0; i < totalItems; ++i) {
                int y = i * rowStep - m_scrollOffset;
                if (y + rowHeight < 0 || y > h) continue;

                bool isSelected = (i == m_selectedIndex);
                bool isHovered  = (i == m_hoveredIndex);
                draw_list_item(g, static_cast<size_t>(i), y, itemW, rowHeight, isSelected, isHovered, listFocused);
            }

            if (needScroll) {
                const float sbX = static_cast<float>(w - scrollBarW);
                const float sbY = dpf(static_cast<float>(UiMetrics::SPACE_4));
                const float sbH = std::max(dpf(20.0f), static_cast<float>(h) - dpf(static_cast<float>(UiMetrics::SPACE_8)));
                const float sbR = dpf(UiMetrics::RADIUS_SCROLL);

                Gdiplus::SolidBrush trackBr(HairlineGdipColor(pal, 14));
                Gdiplus::GraphicsPath trackPath;
                AddRoundedRect(trackPath, Gdiplus::RectF(sbX, sbY, static_cast<float>(scrollBarW), sbH), sbR);
                g.FillPath(&trackBr, &trackPath);

                const float thumbH = std::min(sbH, std::max(dpf(static_cast<float>(UiMetrics::SPACE_32)),
                    (static_cast<float>(h) / static_cast<float>(totalContentHeight)) * sbH));
                const float scrollRatio = (maxScroll > 0) ? (static_cast<float>(m_scrollOffset) / static_cast<float>(maxScroll)) : 0.0f;
                const float thumbY = sbY + scrollRatio * (sbH - thumbH);

                Gdiplus::Color thumbColor;
                if (m_isDraggingScroll) {
                    thumbColor = ToGdip(pal.textSecondary, 185);
                } else if (m_scrollThumbHovered) {
                    thumbColor = ToGdip(pal.textMuted, 165);
                } else {
                    thumbColor = ToGdip(pal.textMuted, 95);
                }

                Gdiplus::SolidBrush thumbBr(thumbColor);
                Gdiplus::GraphicsPath thumbPath;
                AddRoundedRect(thumbPath, Gdiplus::RectF(sbX, thumbY, static_cast<float>(scrollBarW), thumbH), sbR);
                g.FillPath(&thumbBr, &thumbPath);
            }
        }

        BitBlt(hdc, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, oldBmp);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE: {
        int mx = GET_X_LPARAM(lParam);
        int my = GET_Y_LPARAM(lParam);
        RECT rc{};
        GetClientRect(hWnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        int totalItems = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            totalItems = static_cast<int>(m_rows.size());
        }
        int rowStep = std::max(1, get_row_step());
        int totalContentHeight = totalItems * rowStep;
        bool needScroll = totalContentHeight > h;
        int maxScroll = needScroll ? (totalContentHeight - h) : 0;
        int scrollReserve = dp(UiMetrics::SCROLL_RESERVE);

        if (m_isDraggingScroll) {
            if (needScroll) {
                float sbH = std::max(dpf(20.0f), static_cast<float>(h) - dpf(8.0f));
                float thumbH = std::min(sbH, std::max(dpf(32.0f), (static_cast<float>(h) / static_cast<float>(totalContentHeight)) * sbH));
                float availableTrack = sbH - thumbH;
                if (availableTrack > 0.0f) {
                    float deltaY = static_cast<float>(my - m_dragStartY);
                    float offsetDelta = (deltaY / availableTrack) * static_cast<float>(maxScroll);
                    m_scrollOffset = std::clamp(static_cast<int>(m_dragStartOffset + offsetDelta), 0, maxScroll);
                    InvalidateRect(hWnd, nullptr, FALSE);
                }
            }
            return 0;
        }

        bool overScrollArea = needScroll && (mx >= (w - scrollReserve));
        if (overScrollArea) {
            if (m_hoveredIndex != -1) {
                m_hoveredIndex = -1;
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            float sbY = dpf(4.0f);
            float sbH = std::max(dpf(20.0f), static_cast<float>(h) - dpf(8.0f));
            float thumbH = std::min(sbH, std::max(dpf(32.0f), (static_cast<float>(h) / static_cast<float>(totalContentHeight)) * sbH));
            float scrollRatio = (maxScroll > 0) ? (static_cast<float>(m_scrollOffset) / static_cast<float>(maxScroll)) : 0.0f;
            float thumbY = sbY + scrollRatio * (sbH - thumbH);

            bool overThumb = (my >= thumbY && my <= thumbY + thumbH);
            if (m_scrollThumbHovered != overThumb) {
                m_scrollThumbHovered = overThumb;
                InvalidateRect(hWnd, nullptr, FALSE);
            }
        } else {
            if (m_scrollThumbHovered) {
                m_scrollThumbHovered = false;
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            int contentY = my + m_scrollOffset;
            int idx = (contentY >= 0) ? (contentY / rowStep) : -1;
            if (idx >= 0 && idx < totalItems) {
                if (idx != m_hoveredIndex) {
                    m_hoveredIndex = idx;
                    InvalidateRect(hWnd, nullptr, FALSE);
                }
            } else if (m_hoveredIndex != -1) {
                m_hoveredIndex = -1;
                InvalidateRect(hWnd, nullptr, FALSE);
            }
        }

        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(TRACKMOUSEEVENT);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hWnd;
        TrackMouseEvent(&tme);
        break;
    }

    case WM_MOUSELEAVE: {
        if (!m_isDraggingScroll) {
            m_hoveredIndex = -1;
            m_scrollThumbHovered = false;
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        break;
    }

    case WM_LBUTTONDOWN: {
        SetFocus(hWnd);
        int mx = GET_X_LPARAM(lParam);
        int my = GET_Y_LPARAM(lParam);
        RECT rc{};
        GetClientRect(hWnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        int rowStep = std::max(1, get_row_step());
        int scrollReserve = dp(UiMetrics::SCROLL_RESERVE);
        bool startDrag = false;
        bool changed = false;

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            int totalItems = static_cast<int>(m_rows.size());
            int totalContentHeight = totalItems * rowStep;
            bool needScroll = totalContentHeight > h;
            int maxScroll = needScroll ? (totalContentHeight - h) : 0;

            if (needScroll && mx >= (w - scrollReserve)) {
                float sbY = dpf(4.0f);
                float sbH = std::max(dpf(20.0f), static_cast<float>(h) - dpf(8.0f));
                float thumbH = std::min(sbH, std::max(dpf(32.0f), (static_cast<float>(h) / static_cast<float>(totalContentHeight)) * sbH));
                float scrollRatio = (maxScroll > 0) ? (static_cast<float>(m_scrollOffset) / static_cast<float>(maxScroll)) : 0.0f;
                float thumbY = sbY + scrollRatio * (sbH - thumbH);

                if (my >= thumbY && my <= thumbY + thumbH) {
                    m_isDraggingScroll = true;
                    m_dragStartY = my;
                    m_dragStartOffset = m_scrollOffset;
                    startDrag = true;
                } else if (my < thumbY) {
                    m_scrollOffset = std::max(0, m_scrollOffset - h);
                } else {
                    m_scrollOffset = std::min(maxScroll, m_scrollOffset + h);
                }
                changed = true;
            } else {
                int contentY = my + m_scrollOffset;
                int idx = (contentY >= 0) ? (contentY / rowStep) : -1;
                if (idx >= 0 && idx < totalItems) {
                    m_selectedIndex = idx;
                    m_userChangedSelection = true;
                    changed = true;
                }
            }
        }

        update_apply_button();
        if (startDrag) {
            SetCapture(hWnd);
        }
        if (changed) {
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        if (m_isDraggingScroll) {
            m_isDraggingScroll = false;
            ReleaseCapture();
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        break;
    }

    case WM_CAPTURECHANGED: {
        m_isDraggingScroll = false;
        break;
    }

    case WM_LBUTTONDBLCLK: {
        int mx = GET_X_LPARAM(lParam);
        int my = GET_Y_LPARAM(lParam);
        RECT rc{};
        GetClientRect(hWnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        int rowStep = std::max(1, get_row_step());
        int scrollReserve = dp(UiMetrics::SCROLL_RESERVE);

        bool sameSelection = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            int totalItems = static_cast<int>(m_rows.size());
            bool needScroll = (totalItems * rowStep) > h;
            if (!needScroll || mx < w - scrollReserve) {
                int contentY = my + m_scrollOffset;
                int idx = (contentY >= 0) ? (contentY / rowStep) : -1;
                // A completion can reorder rows between the two clicks.
                sameSelection = idx >= 0 && idx == m_selectedIndex && contentY % rowStep < get_row_height();
            }
        }
        if (sameSelection) on_apply();
        return 0;
    }

    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        if ((delta > 0 && m_wheelAccum < 0) || (delta < 0 && m_wheelAccum > 0)) {
            m_wheelAccum = 0;
        }
        int rowStep = std::max(1, get_row_step());
        m_wheelAccum += delta * rowStep;
        int movePx = m_wheelAccum / WHEEL_DELTA;
        m_wheelAccum %= WHEEL_DELTA;
        if (movePx != 0) {
            RECT rc{};
            GetClientRect(hWnd, &rc);
            int totalH = 0;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                totalH = static_cast<int>(m_rows.size()) * rowStep;
            }
            int maxScroll = std::max<int>(0, totalH - static_cast<int>(rc.bottom - rc.top));
            m_scrollOffset = std::clamp(m_scrollOffset - movePx, 0, maxScroll);
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_KEYDOWN: {
        int rowStep = std::max(1, get_row_step());
        RECT rc{};
        GetClientRect(hWnd, &rc);
        int clientH = rc.bottom - rc.top;

        if (wParam == VK_UP) {
            bool updated = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                int totalItems = static_cast<int>(m_rows.size());
                if (totalItems > 0) {
                    m_selectedIndex = std::clamp(m_selectedIndex - 1, 0, totalItems - 1);
                    m_userChangedSelection = true;
                    int targetY = m_selectedIndex * rowStep;
                    if (targetY < m_scrollOffset) m_scrollOffset = targetY;
                    updated = true;
                }
            }
            if (updated) {
                update_apply_button();
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == VK_DOWN) {
            bool updated = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                int totalItems = static_cast<int>(m_rows.size());
                if (totalItems > 0) {
                    m_selectedIndex = std::clamp(m_selectedIndex + 1, 0, totalItems - 1);
                    m_userChangedSelection = true;
                    int targetY = (m_selectedIndex + 1) * rowStep;
                    if (targetY > m_scrollOffset + clientH) {
                        m_scrollOffset = targetY - clientH;
                    }
                    updated = true;
                }
            }
            if (updated) {
                update_apply_button();
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == VK_PRIOR) {
            m_scrollOffset = std::max(0, m_scrollOffset - clientH);
            InvalidateRect(hWnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_NEXT) {
            int totalItems = 0;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                totalItems = static_cast<int>(m_rows.size());
            }
            int maxScroll = std::max<int>(0, totalItems * rowStep - clientH);
            m_scrollOffset = std::min(maxScroll, m_scrollOffset + clientH);
            InvalidateRect(hWnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_RETURN) {
            on_apply();
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            on_close();
            return 0;
        }
        break;
    }

    case WM_SETCURSOR: {
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(hWnd, &pt);
        RECT rc{};
        GetClientRect(hWnd, &rc);
        int rowStep = std::max(1, get_row_step());
        int totalItems = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            totalItems = static_cast<int>(m_rows.size());
        }
        bool needScroll = (totalItems * rowStep) > (rc.bottom - rc.top);
        int scrollReserve = dp(UiMetrics::SCROLL_RESERVE);
        bool overScroll = needScroll && pt.x >= (rc.right - rc.left - scrollReserve);
        int contentY = pt.y + m_scrollOffset;
        int idx = (contentY >= 0) ? (contentY / rowStep) : -1;
        bool overRow = !overScroll && idx >= 0 && idx < totalItems;
        SetCursor(LoadCursorW(nullptr, overRow ? IDC_HAND : IDC_ARROW));
        return TRUE;
    }

    case WM_NCDESTROY: {
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0);
        if (m_hListWnd == hWnd) {
            m_hListWnd = nullptr;
        }
        return 0;
    }
    }

    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

} // namespace quickdns
