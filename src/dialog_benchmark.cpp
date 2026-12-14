#include "dialog_benchmark.h"
#include "encoding_utils.h"
#include "resource.h"
#include "app_icon.h"
#include "ui_palette.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <thread>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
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
    constexpr const wchar_t* DIALOG_CLASS_NAME = L"QuickDNS_BenchmarkDialogClass";
    constexpr const wchar_t* LIST_CLASS_NAME   = L"QuickDNS_BenchmarkListClass";

    constexpr int DIALOG_CLIENT_WIDTH  = 900;
    constexpr int DIALOG_CLIENT_HEIGHT = 720;
    constexpr int DIALOG_MIN_WIDTH     = 760;
    constexpr int DIALOG_MIN_HEIGHT    = 560;

    constexpr int ROW_HEIGHT_BASE = 52;
    constexpr int ROW_GAP_BASE    = quickdns::UiMetrics::SPACE_4;

    constexpr int TOOLBAR_TOP_BASE       = 68;
    constexpr int TOOLBAR_HEIGHT_BASE    = 88;
    constexpr int TOOLBAR_PAD_BASE       = quickdns::UiMetrics::SPACE_8;
    constexpr int TOOLBAR_ROW1_Y_BASE    = 76;
    constexpr int TOOLBAR_ROW2_Y_BASE    = 116;
    constexpr int TOOLBAR_LABEL_COL_BASE = 64;

    constexpr int VERDICT_TOP_BASE       = 168;
    constexpr int VERDICT_HEIGHT_BASE    = 56;

    constexpr int COL_HEADER_TOP_BASE    = 236;
    constexpr int LIST_TOP_BASE          = 260;

    constexpr int FOOTER_GAP_BASE           = quickdns::UiMetrics::GROUP_GAP;
    constexpr int FOOTER_BTN_H_BASE         = quickdns::UiMetrics::ROW_DEFAULT;
    constexpr int FOOTER_MARGIN_BOTTOM_BASE = quickdns::UiMetrics::SPACE_20;

    constexpr UINT WM_APP_BENCHMARK_PING_UPDATE  = WM_APP + 20;
    constexpr UINT WM_APP_BENCHMARK_TIMED_FINISH = WM_APP + 21;
    constexpr UINT_PTR ID_TIMER_BENCHMARK_CLOCK  = 5001;

    constexpr int IDC_EDIT_BENCHMARK_DOMAIN       = 1210;
    constexpr int IDC_BTN_BENCHMARK_AI_PRESETS    = 1211;
    constexpr int IDC_BTN_FILTER_ALL              = 1212;
    constexpr int IDC_BTN_FILTER_SMART            = 1213;
    constexpr int IDC_BTN_DUR_10                  = 1214;
    constexpr int IDC_BTN_DUR_30                  = 1215;
    constexpr int IDC_BTN_DUR_60                  = 1216;
    constexpr int IDC_BTN_DUR_CONT                = 1217;
    constexpr int IDC_BTN_BENCHMARK_START_STOP    = 1218;
    constexpr int IDC_BTN_BENCHMARK_RESET         = 1219;
    constexpr int IDC_BTN_BENCHMARK_APPLY_SMART   = 1220;
    constexpr int IDC_BTN_BENCHMARK_PAUSE         = 1221;

    constexpr int IDM_PRESET_BASE = 3100;

    struct PresetEntry {
        int id;
        const wchar_t* label;
        const char* domain;
    };

    const PresetEntry AI_PRESETS[] = {
        { IDM_PRESET_BASE + 0, L"ChatGPT (chatgpt.com)", "chatgpt.com" },
        { IDM_PRESET_BASE + 1, L"Claude (claude.ai)", "claude.ai" },
        { IDM_PRESET_BASE + 2, L"Gemini (gemini.google.com)", "gemini.google.com" },
        { IDM_PRESET_BASE + 3, L"Microsoft Copilot (copilot.microsoft.com)", "copilot.microsoft.com" },
        { IDM_PRESET_BASE + 4, L"Perplexity AI (perplexity.ai)", "perplexity.ai" },
        { IDM_PRESET_BASE + 5, L"DeepSeek (deepseek.com)", "deepseek.com" },
        { IDM_PRESET_BASE + 6, L"Grok (grok.com)", "grok.com" },
        { IDM_PRESET_BASE + 7, L"Midjourney (midjourney.com)", "midjourney.com" },
        { IDM_PRESET_BASE + 8, L"Poe (poe.com)", "poe.com" },
        { IDM_PRESET_BASE + 9, L"Sora (sora.com)", "sora.com" },
        { IDM_PRESET_BASE + 10, L"NotebookLM (notebooklm.google.com)", "notebooklm.google.com" },
        { 0, nullptr, nullptr },
        { IDM_PRESET_BASE + 20, L"YouTube (youtube.com)", "youtube.com" },
        { IDM_PRESET_BASE + 21, L"Discord (discord.com)", "discord.com" },
        { IDM_PRESET_BASE + 22, L"Steam (steamcommunity.com)", "steamcommunity.com" },
        { IDM_PRESET_BASE + 23, L"Twitch (twitch.tv)", "twitch.tv" },
        { IDM_PRESET_BASE + 24, L"Google (google.com)", "google.com" },
        { IDM_PRESET_BASE + 25, L"GitHub (github.com)", "github.com" },
        { IDM_PRESET_BASE + 26, L"Roblox (roblox.com)", "roblox.com" },
        { IDM_PRESET_BASE + 27, L"Yandex (ya.ru)", "ya.ru" }
    };

    std::string select_profile_target_ip(const DnsProfile& p) {
        if (!p.primary_ipv4.empty()) return p.primary_ipv4;
        if (!p.primary_ipv6.empty()) return p.primary_ipv6;
        if (!p.secondary_ipv4.empty()) return p.secondary_ipv4;
        if (!p.secondary_ipv6.empty()) return p.secondary_ipv6;
        return {};
    }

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
                float next = quickdns::EaseOutStep(anim->hover, anim->targetHover);
                anim->hover = next;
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
}

namespace quickdns {

int BenchmarkDialog::dp(int px) const {
    return MulDiv(px, static_cast<int>(m_dpi), 96);
}

float BenchmarkDialog::dpf(float px) const {
    return px * (static_cast<float>(m_dpi) / 96.0f);
}

int BenchmarkDialog::get_row_height() const {
    return dp(ROW_HEIGHT_BASE);
}

int BenchmarkDialog::get_row_gap() const {
    return dp(ROW_GAP_BASE);
}

int BenchmarkDialog::get_row_step() const {
    return get_row_height() + get_row_gap();
}

RECT BenchmarkDialog::get_verdict_invalidate_rect() const {
    RECT rcClient{};
    if (m_hWnd && IsWindow(m_hWnd)) {
        GetClientRect(m_hWnd, &rcClient);
    }
    int marginX = dp(UiMetrics::MARGIN_DIALOG);
    return RECT{
        marginX - dp(2),
        dp(VERDICT_TOP_BASE) - dp(2),
        rcClient.right - marginX + dp(2),
        dp(VERDICT_TOP_BASE + VERDICT_HEIGHT_BASE) + dp(4)
    };
}

std::optional<std::string> BenchmarkDialog::show(
    HWND hParent,
    HINSTANCE hInstance,
    const std::vector<DnsProfile>& profiles,
    const std::string& currentActiveId,
    bool isDarkMode,
    UiStyle uiStyle)
{
    BenchmarkDialog dlg(hParent, hInstance, profiles, currentActiveId, isDarkMode, uiStyle);
    if (!dlg.create_dialog_window()) {
        return std::nullopt;
    }

    if (hParent && IsWindow(hParent)) {
        EnableWindow(hParent, FALSE);
    }

    dlg.start_ping_worker();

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

    dlg.stop_ping_worker();

    if (dlg.m_hWnd && IsWindow(dlg.m_hWnd)) {
        DestroyWindow(dlg.m_hWnd);
        dlg.m_hWnd = nullptr;
    }

    return dlg.m_selectedProfileId;
}

BenchmarkDialog::BenchmarkDialog(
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
    auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    COLORREF inputBg = (m_uiStyle == UiStyle::LiquidGlass) ? pal.surfaceRaised : pal.bgDeep;
    m_hbrBg = CreateSolidBrush(SampleCanvasColor(0.5f, pal, m_isDarkMode, m_uiStyle));
    m_hbrCard = CreateSolidBrush(pal.cardBg);
    m_hbrInput = CreateSolidBrush(inputBg);

    for (const auto& p : profiles) {
        BenchmarkItem item;
        item.profile = p;
        item.doh_template = p.doh_template;
        if (p.is_dhcp) {
            item.current_ping = 0;
            item.status_text = L"Авто";
            item.quality_label = L"Провайдер";
            item.quality = DnsQuality::Fast;
        } else {
            item.status_text = L"Ожидание";
            item.quality_label.clear();
            item.quality = DnsQuality::Moderate;
        }
        m_items.push_back(std::move(item));
    }

    update_filtered_indices_locked();

    for (size_t i = 0; i < m_items.size(); ++i) {
        if (m_items[i].profile.id == m_currentActiveId) {
            for (size_t f = 0; f < m_filteredIndices.size(); ++f) {
                if (m_filteredIndices[f] == i) {
                    m_selectedIndex = static_cast<int>(f);
                    break;
                }
            }
            break;
        }
    }

    setup_fonts();
}

BenchmarkDialog::~BenchmarkDialog() {
    stop_ping_worker();

    m_gpMonoMeta.reset();
    m_gpMonoPing.reset();
    m_gpSmallSemibold.reset();
    m_gpSmallRegular.reset();
    m_gpBodySemibold.reset();
    m_gpBodyRegular.reset();
    m_gpHeaderTitle.reset();

    if (m_hFontRegular) DeleteObject(m_hFontRegular);
    if (m_hFontSemibold) DeleteObject(m_hFontSemibold);
    if (m_hFontSmall) DeleteObject(m_hFontSmall);

    if (m_hbrBg) DeleteObject(m_hbrBg);
    if (m_hbrCard) DeleteObject(m_hbrCard);
    if (m_hbrInput) DeleteObject(m_hbrInput);

    UnregisterClassW(DIALOG_CLASS_NAME, m_hInstance);
    UnregisterClassW(LIST_CLASS_NAME, m_hInstance);
}

void BenchmarkDialog::setup_fonts() {
    m_gpMonoMeta.reset();
    m_gpMonoPing.reset();
    m_gpSmallSemibold.reset();
    m_gpSmallRegular.reset();
    m_gpBodySemibold.reset();
    m_gpBodyRegular.reset();
    m_gpHeaderTitle.reset();

    if (m_hFontRegular)  { DeleteObject(m_hFontRegular);  m_hFontRegular = nullptr; }
    if (m_hFontSemibold) { DeleteObject(m_hFontSemibold); m_hFontSemibold = nullptr; }
    if (m_hFontSmall)    { DeleteObject(m_hFontSmall);    m_hFontSmall = nullptr; }

    m_hFontRegular  = create_ui_hfont(dp(UiMetrics::FONT_BODY), FW_NORMAL);
    m_hFontSemibold = create_ui_hfont(dp(UiMetrics::FONT_BODY), FW_SEMIBOLD);
    m_hFontSmall    = create_ui_hfont(dp(UiMetrics::FONT_SMALL), FW_NORMAL);

    m_gpHeaderTitle   = create_ui_semibold_font(dpf(static_cast<float>(UiMetrics::FONT_TITLE)));
    m_gpBodyRegular   = create_ui_font(dpf(static_cast<float>(UiMetrics::FONT_BODY)));
    m_gpBodySemibold  = create_ui_semibold_font(dpf(static_cast<float>(UiMetrics::FONT_BODY)));
    m_gpSmallRegular  = create_ui_font(dpf(static_cast<float>(UiMetrics::FONT_SMALL)));
    m_gpSmallSemibold = create_ui_semibold_font(dpf(static_cast<float>(UiMetrics::FONT_SMALL)));
    m_gpMonoPing      = create_mono_font(dpf(static_cast<float>(UiMetrics::FONT_BODY)));
    m_gpMonoMeta      = create_mono_font(dpf(static_cast<float>(UiMetrics::FONT_SMALL)));
}

void BenchmarkDialog::apply_fonts_to_controls() {
    if (m_hEditDomain && IsWindow(m_hEditDomain)) {
        SendMessageW(m_hEditDomain, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontRegular), TRUE);
    }
    HWND btns[] = {
        m_hBtnAiPresets, m_hBtnFilterAll, m_hBtnFilterSmart,
        m_hBtnDur10, m_hBtnDur30, m_hBtnDur60, m_hBtnDurCont,
        m_hBtnStartStop, m_hBtnReset, m_hBtnApply, m_hBtnApplySmart,
        m_hBtnPauseResume, m_hBtnClose
    };
    for (HWND hBtn : btns) {
        if (hBtn && IsWindow(hBtn)) {
            InvalidateRect(hBtn, nullptr, FALSE);
        }
    }
}

void BenchmarkDialog::update_filtered_indices_locked() {
    m_filteredIndices.clear();
    for (size_t i = 0; i < m_items.size(); ++i) {
        if (!m_filterOnlySmartDns || m_items[i].profile.is_smart_dns) {
            m_filteredIndices.push_back(i);
        }
    }
    if (m_filteredIndices.empty()) {
        m_selectedIndex = -1;
    } else if (m_selectedIndex < 0 || m_selectedIndex >= static_cast<int>(m_filteredIndices.size())) {
        m_selectedIndex = 0;
    }
}

bool BenchmarkDialog::create_dialog_window() {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &BenchmarkDialog::dialog_proc_thunk;
    wc.hInstance = m_hInstance;
    wc.hIcon = LoadIconW(m_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = DIALOG_CLASS_NAME;
    RegisterClassExW(&wc);

    WNDCLASSEXW lwc = {};
    lwc.cbSize = sizeof(WNDCLASSEXW);
    lwc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    lwc.lpfnWndProc = &BenchmarkDialog::list_proc_thunk;
    lwc.hInstance = m_hInstance;
    lwc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    lwc.hbrBackground = nullptr;
    lwc.lpszClassName = LIST_CLASS_NAME;
    RegisterClassExW(&lwc);

    DWORD dwStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_VISIBLE;
    DWORD dwExStyle = WS_EX_DLGMODALFRAME;
    RECT wr = { 0, 0, dp(DIALOG_CLIENT_WIDTH), dp(DIALOG_CLIENT_HEIGHT) };
    adjust_window_rect_for_dpi(&wr, dwStyle, FALSE, dwExStyle, m_dpi);
    int winWidth = wr.right - wr.left;
    int winHeight = wr.bottom - wr.top;

    RECT rcWork = get_monitor_work_area(m_hParent);
    int workW = std::max(320, static_cast<int>(rcWork.right - rcWork.left));
    int workH = std::max(280, static_cast<int>(rcWork.bottom - rcWork.top));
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
        DIALOG_CLASS_NAME,
        L"Тест скорости и стабильности DNS",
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

void BenchmarkDialog::apply_theme() {
    ApplyWindowStyleBackdrop(m_hWnd, m_isDarkMode, m_uiStyle);
}

LRESULT CALLBACK BenchmarkDialog::domain_edit_subclass(
    HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
    UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    auto* pDlg = reinterpret_cast<BenchmarkDialog*>(dwRefData);
    if (!pDlg) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

    auto invalidateDomBox = [pDlg]() {
        if (pDlg->m_hWnd && IsWindow(pDlg->m_hWnd)) {
            RECT rcInv = pDlg->m_domainBoxRect;
            InflateRect(&rcInv, 2, 2);
            InvalidateRect(pDlg->m_hWnd, &rcInv, FALSE);
        }
    };

    switch (uMsg) {
    case WM_SETFOCUS: {
        pDlg->m_domainEditFocused = true;
        invalidateDomBox();
        break;
    }
    case WM_KILLFOCUS: {
        pDlg->m_domainEditFocused = false;
        invalidateDomBox();
        break;
    }
    case WM_MOUSEMOVE: {
        if (!pDlg->m_domainEditHovered) {
            pDlg->m_domainEditHovered = true;
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hWnd;
            TrackMouseEvent(&tme);
            invalidateDomBox();
        }
        break;
    }
    case WM_MOUSELEAVE: {
        pDlg->m_domainEditHovered = false;
        invalidateDomBox();
        break;
    }
    case WM_CHAR: {
        if (wParam == VK_RETURN) {
            pDlg->start_timed_test();
            return 0;
        }
        break;
    }
    case WM_NCDESTROY: {
        RemoveWindowSubclass(hWnd, domain_edit_subclass, uIdSubclass);
        return 0;
    }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void BenchmarkDialog::create_controls() {
    m_hEditDomain = CreateWindowExW(0, WC_EDITW, L"google.com",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, dp(160), dp(UiMetrics::BODY_LINE_H),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_BENCHMARK_DOMAIN)), m_hInstance, nullptr);
    SendMessageW(m_hEditDomain, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFontRegular), TRUE);
    SendMessageW(m_hEditDomain, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Например, chatgpt.com"));
    SetWindowSubclass(m_hEditDomain, domain_edit_subclass, 210, reinterpret_cast<DWORD_PTR>(this));

    m_hBtnAiPresets = CreateWindowExW(0, WC_BUTTONW, L"Выбрать сайт",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(156), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BENCHMARK_AI_PRESETS)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnAiPresets, 211);

    m_hBtnFilterAll = CreateWindowExW(0, WC_BUTTONW, L"Все DNS",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(84), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_FILTER_ALL)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnFilterAll, 212);

    m_hBtnFilterSmart = CreateWindowExW(0, WC_BUTTONW, L"Только SmartDNS",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(136), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_FILTER_SMART)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnFilterSmart, 213);

    m_hBtnDur10 = CreateWindowExW(0, WC_BUTTONW, L"10 с",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(56), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_DUR_10)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnDur10, 214);

    m_hBtnDur30 = CreateWindowExW(0, WC_BUTTONW, L"30 с",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(56), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_DUR_30)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnDur30, 215);

    m_hBtnDur60 = CreateWindowExW(0, WC_BUTTONW, L"60 с",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(56), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_DUR_60)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnDur60, 216);

    m_hBtnDurCont = CreateWindowExW(0, WC_BUTTONW, L"Непрерывно",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(104), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_DUR_CONT)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnDurCont, 217);

    m_hBtnStartStop = CreateWindowExW(0, WC_BUTTONW, L"Старт (30 с)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(132), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BENCHMARK_START_STOP)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnStartStop, 218);

    m_hBtnPauseResume = CreateWindowExW(0, WC_BUTTONW, L"Пауза",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(104), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BENCHMARK_PAUSE)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnPauseResume, 103);

    m_hBtnReset = CreateWindowExW(0, WC_BUTTONW, L"Сбросить",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(92), dp(UiMetrics::ROW_COMPACT),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BENCHMARK_RESET)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnReset, 219);

    m_hListWnd = CreateWindowExW(
        0,
        LIST_CLASS_NAME,
        L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        0, 0, dp(400), dp(200),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LIST_BENCHMARK)), m_hInstance, this
    );

    m_hBtnClose = CreateWindowExW(0, WC_BUTTONW, L"Закрыть",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(100), dp(FOOTER_BTN_H_BASE),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BENCHMARK_CLOSE)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnClose, 104);

    m_hBtnApplySmart = CreateWindowExW(0, WC_BUTTONW, L"Применить лучший SmartDNS",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(220), dp(FOOTER_BTN_H_BASE),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BENCHMARK_APPLY_SMART)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnApplySmart, 102);

    m_hBtnApply = CreateWindowExW(0, WC_BUTTONW, L"Применить выбранный",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, dp(188), dp(FOOTER_BTN_H_BASE),
        m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BENCHMARK_APPLY)), m_hInstance, nullptr);
    attach_button_effects(m_hBtnApply, 101);

    reposition_controls();
    start_timed_test();
}

void BenchmarkDialog::reposition_controls() {
    if (!m_hWnd || !IsWindow(m_hWnd)) return;
    RECT rcClient = {};
    GetClientRect(m_hWnd, &rcClient);
    int clientWidth = rcClient.right - rcClient.left;
    int clientHeight = rcClient.bottom - rcClient.top;

    int marginX = dp(UiMetrics::MARGIN_DIALOG);
    int contentWidth = clientWidth - (marginX * 2);
    if (contentWidth < dp(240) || clientHeight < dp(200)) return;

    int toolbarPad = dp(TOOLBAR_PAD_BASE);
    int ctrlH = dp(UiMetrics::ROW_COMPACT);
    int gap4 = dp(UiMetrics::SPACE_4);
    int gap8 = dp(UiMetrics::SPACE_8);
    int gap12 = dp(UiMetrics::SPACE_12);

    // Row 1 inside unified toolbar panel: Domain input + Presets | Filter segmented pair
    int row1Y = dp(TOOLBAR_ROW1_Y_BASE);
    int chipFilterSmartW = dp(136);
    int chipFilterAllW   = dp(84);
    int chipFilterSmartX = marginX + contentWidth - toolbarPad - chipFilterSmartW;
    int chipFilterAllX   = chipFilterSmartX - gap4 - chipFilterAllW;

    int editDomX = marginX + dp(TOOLBAR_LABEL_COL_BASE);
    int btnAiW   = dp(156);
    int availableEditW = (chipFilterAllX - gap12) - (editDomX + gap8 + btnAiW);
    int editDomW = std::clamp(availableEditW, dp(120), dp(280));
    m_domainBoxRect = { editDomX, row1Y, editDomX + editDomW, row1Y + ctrlH };

    if (m_hEditDomain) {
        int editH = dp(UiMetrics::BODY_LINE_H);
        int editY = row1Y + (ctrlH - editH) / 2;
        SetWindowPos(m_hEditDomain, nullptr,
            editDomX + gap12, editY, std::max(dp(60), editDomW - (gap12 * 2)), editH, SWP_NOZORDER);
    }
    int btnAiX = editDomX + editDomW + gap8;
    if (m_hBtnAiPresets) {
        SetWindowPos(m_hBtnAiPresets, nullptr, btnAiX, row1Y, btnAiW, ctrlH, SWP_NOZORDER);
    }
    if (m_hBtnFilterAll) {
        SetWindowPos(m_hBtnFilterAll, nullptr, chipFilterAllX, row1Y, chipFilterAllW, ctrlH, SWP_NOZORDER);
    }
    if (m_hBtnFilterSmart) {
        SetWindowPos(m_hBtnFilterSmart, nullptr, chipFilterSmartX, row1Y, chipFilterSmartW, ctrlH, SWP_NOZORDER);
    }

    // Row 2 inside unified toolbar panel: Duration segmented group | Transport controls
    int row2Y        = dp(TOOLBAR_ROW2_Y_BASE);
    int chipDur10W   = dp(56);
    int chipDur30W   = dp(56);
    int chipDur60W   = dp(56);
    int chipDurContW = dp(104);

    int dur10X   = marginX + dp(TOOLBAR_LABEL_COL_BASE);
    int dur30X   = dur10X + chipDur10W + gap4;
    int dur60X   = dur30X + chipDur30W + gap4;
    int durContX = dur60X + chipDur60W + gap4;

    if (m_hBtnDur10)   SetWindowPos(m_hBtnDur10, nullptr, dur10X, row2Y, chipDur10W, ctrlH, SWP_NOZORDER);
    if (m_hBtnDur30)   SetWindowPos(m_hBtnDur30, nullptr, dur30X, row2Y, chipDur30W, ctrlH, SWP_NOZORDER);
    if (m_hBtnDur60)   SetWindowPos(m_hBtnDur60, nullptr, dur60X, row2Y, chipDur60W, ctrlH, SWP_NOZORDER);
    if (m_hBtnDurCont) SetWindowPos(m_hBtnDurCont, nullptr, durContX, row2Y, chipDurContW, ctrlH, SWP_NOZORDER);

    int btnResetW = dp(92);
    int btnPauseW = dp(104);
    int btnStartW = dp(132);
    int btnResetX = marginX + contentWidth - toolbarPad - btnResetW;
    int btnPauseX = btnResetX - gap8 - btnPauseW;
    int btnStartX = btnPauseX - gap8 - btnStartW;

    if (m_hBtnStartStop)   SetWindowPos(m_hBtnStartStop, nullptr, btnStartX, row2Y, btnStartW, ctrlH, SWP_NOZORDER);
    if (m_hBtnPauseResume) SetWindowPos(m_hBtnPauseResume, nullptr, btnPauseX, row2Y, btnPauseW, ctrlH, SWP_NOZORDER);
    if (m_hBtnReset)       SetWindowPos(m_hBtnReset, nullptr, btnResetX, row2Y, btnResetW, ctrlH, SWP_NOZORDER);

    // Server telemetry list
    int listTop            = dp(LIST_TOP_BASE);
    int bottomButtonsH     = dp(FOOTER_BTN_H_BASE);
    int footerBottomMargin = dp(FOOTER_MARGIN_BOTTOM_BASE);
    int gapBelowList       = dp(FOOTER_GAP_BASE);
    int listHeight         = std::max(dp(80), clientHeight - listTop - bottomButtonsH - footerBottomMargin - gapBelowList);

    if (m_hListWnd) {
        SetWindowPos(m_hListWnd, nullptr, marginX, listTop, contentWidth, listHeight, SWP_NOZORDER);
    }

    // Dialog footer: Close (left), Apply Best SmartDNS (secondary) + Apply Selected (primary) on right
    int curY = listTop + listHeight + gapBelowList;

    int btnCloseW      = dp(100);
    int btnApplyW      = dp(188);
    int btnApplySmartW = dp(220);

    int btnApplyX      = marginX + contentWidth - btnApplyW;
    int btnApplySmartX = btnApplyX - gap8 - btnApplySmartW;

    if (m_hBtnClose)      SetWindowPos(m_hBtnClose, nullptr, marginX, curY, btnCloseW, bottomButtonsH, SWP_NOZORDER);
    if (m_hBtnApplySmart) SetWindowPos(m_hBtnApplySmart, nullptr, btnApplySmartX, curY, btnApplySmartW, bottomButtonsH, SWP_NOZORDER);
    if (m_hBtnApply)      SetWindowPos(m_hBtnApply, nullptr, btnApplyX, curY, btnApplyW, bottomButtonsH, SWP_NOZORDER);

    InvalidateRect(m_hWnd, nullptr, FALSE);
    if (m_hListWnd) InvalidateRect(m_hListWnd, nullptr, FALSE);
}

void BenchmarkDialog::reset_all_stats() {
    {
        std::lock_guard<std::mutex> lock(m_itemsMutex);
        for (auto& it : m_items) {
            it.reset_stats();
        }
        m_fastestIndex = -1;
        m_mostStableIndex = -1;
        m_fastestSmartIndex = -1;
        m_mostStableSmartIndex = -1;
        m_verdictFastest.clear();
        m_verdictStable.clear();
        m_verdictSmartFastest.clear();
        m_verdictSmartStable.clear();
        m_timedFinished = false;
    }
    {
        std::lock_guard<std::mutex> tlock(m_timerMutex);
        auto now = std::chrono::steady_clock::now();
        m_timedStartTime = now;
        m_pauseStartTime = now;
    }
    m_elapsedSec.store(0, std::memory_order_release);

    if (m_hWnd && IsWindow(m_hWnd)) {
        InvalidateRect(m_hWnd, nullptr, FALSE);
    }
    if (m_hListWnd && IsWindow(m_hListWnd)) {
        InvalidateRect(m_hListWnd, nullptr, FALSE);
    }
}

void BenchmarkDialog::set_duration_mode(BenchmarkDurationMode mode) {
    m_durationMode = mode;
    int newTarget = 30;
    switch (mode) {
    case BenchmarkDurationMode::Timed10s:   newTarget = 10; break;
    case BenchmarkDurationMode::Timed60s:   newTarget = 60; break;
    case BenchmarkDurationMode::Continuous: newTarget = 0;  break;
    case BenchmarkDurationMode::Timed30s:
    default:
        newTarget = 30;
        break;
    }
    m_targetDurationSec.store(newTarget, std::memory_order_release);

    if (mode == BenchmarkDurationMode::Continuous && m_isTimedRunning.load(std::memory_order_acquire)) {
        m_isTimedRunning.store(false, std::memory_order_release);
        if (m_hWnd && IsWindow(m_hWnd)) {
            KillTimer(m_hWnd, ID_TIMER_BENCHMARK_CLOCK);
        }
    }

    if (!m_isTimedRunning.load(std::memory_order_acquire) && m_hBtnStartStop && IsWindow(m_hBtnStartStop)) {
        if (m_durationMode == BenchmarkDurationMode::Continuous) {
            SetWindowTextW(m_hBtnStartStop, L"Тест стабильности");
        } else {
            std::wstring label = L"Старт (" + std::to_wstring(newTarget) + L" с)";
            SetWindowTextW(m_hBtnStartStop, label.c_str());
        }
    } else if (m_isTimedRunning.load(std::memory_order_acquire)) {
        update_timed_elapsed();
    }

    if (m_hWnd && IsWindow(m_hWnd)) {
        InvalidateRect(m_hWnd, nullptr, FALSE);
    }
}

void BenchmarkDialog::set_filter_smart_only(bool smartOnly) {
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_itemsMutex);
        if (m_filterOnlySmartDns != smartOnly) {
            m_filterOnlySmartDns = smartOnly;
            update_filtered_indices_locked();
            m_scrollOffset = 0;
            m_wheelAccum = 0;
            changed = true;
        }
    }
    if (changed) {
        if (m_hWnd && IsWindow(m_hWnd)) {
            InvalidateRect(m_hWnd, nullptr, FALSE);
        }
        if (m_hListWnd && IsWindow(m_hListWnd)) {
            InvalidateRect(m_hListWnd, nullptr, FALSE);
        }
    }
}

void BenchmarkDialog::show_ai_presets_menu() {
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    for (const auto& entry : AI_PRESETS) {
        if (entry.id == 0) {
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        } else {
            AppendMenuW(hMenu, MF_STRING, static_cast<UINT_PTR>(entry.id), entry.label);
        }
    }

    RECT rcBtn = {};
    GetWindowRect(m_hBtnAiPresets, &rcBtn);

    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_TOPALIGN | TPM_LEFTALIGN,
        rcBtn.left, rcBtn.bottom + dp(2), 0, m_hWnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd >= IDM_PRESET_BASE) {
        for (const auto& entry : AI_PRESETS) {
            if (entry.id == cmd && entry.domain) {
                SetWindowTextW(m_hEditDomain, utf8_to_wide(entry.domain).c_str());
                {
                    std::lock_guard<std::mutex> lock(m_domainMutex);
                    m_targetDomain = entry.domain;
                }
                start_timed_test();
                break;
            }
        }
    }
}

void BenchmarkDialog::start_timed_test() {
    if (m_hEditDomain && IsWindow(m_hEditDomain)) {
        wchar_t domBuf[256] = {};
        GetWindowTextW(m_hEditDomain, domBuf, _countof(domBuf));
        std::string rawDomain = wide_to_utf8(domBuf);
        {
            std::lock_guard<std::mutex> lock(m_domainMutex);
            m_targetDomain = DnsBenchmark::sanitize_domain(rawDomain);
        }
    }

    if (m_isPaused.load(std::memory_order_acquire)) {
        m_isPaused.store(false, std::memory_order_release);
        if (m_hBtnPauseResume && IsWindow(m_hBtnPauseResume)) {
            SetWindowTextW(m_hBtnPauseResume, L"Пауза");
        }
    }

    reset_all_stats();

    if (m_durationMode != BenchmarkDurationMode::Continuous) {
        m_isTimedRunning.store(true, std::memory_order_release);
        if (m_hWnd && IsWindow(m_hWnd)) {
            SetTimer(m_hWnd, ID_TIMER_BENCHMARK_CLOCK, 250, nullptr);
        }
        if (m_hBtnStartStop && IsWindow(m_hBtnStartStop)) {
            SetWindowTextW(m_hBtnStartStop, L"Остановить");
        }
    } else {
        m_isTimedRunning.store(false, std::memory_order_release);
        if (m_hWnd && IsWindow(m_hWnd)) {
            KillTimer(m_hWnd, ID_TIMER_BENCHMARK_CLOCK);
        }
        if (m_hBtnStartStop && IsWindow(m_hBtnStartStop)) {
            SetWindowTextW(m_hBtnStartStop, L"Тест стабильности");
        }
    }

    if (m_hWnd && IsWindow(m_hWnd)) {
        InvalidateRect(m_hWnd, nullptr, FALSE);
    }
}

void BenchmarkDialog::stop_timed_test(bool finishedNaturally) {
    (void)finishedNaturally;
    m_isTimedRunning.store(false, std::memory_order_release);
    if (m_hWnd && IsWindow(m_hWnd)) {
        KillTimer(m_hWnd, ID_TIMER_BENCHMARK_CLOCK);
    }
    {
        std::lock_guard<std::mutex> lock(m_itemsMutex);
        m_timedFinished = true;
    }

    int targetSec = m_targetDurationSec.load(std::memory_order_acquire);
    if (m_hBtnStartStop && IsWindow(m_hBtnStartStop)) {
        if (m_durationMode == BenchmarkDurationMode::Continuous) {
            SetWindowTextW(m_hBtnStartStop, L"Тест стабильности");
        } else {
            std::wstring btnLabel = L"Старт (" + std::to_wstring(targetSec > 0 ? targetSec : 30) + L" с)";
            SetWindowTextW(m_hBtnStartStop, btnLabel.c_str());
        }
    }

    update_verdict();

    if (m_hWnd && IsWindow(m_hWnd)) {
        InvalidateRect(m_hWnd, nullptr, FALSE);
    }
}

void BenchmarkDialog::update_timed_elapsed() {
    if (!m_isTimedRunning.load(std::memory_order_acquire)) return;
    if (m_isPaused.load(std::memory_order_acquire)) return;

    int targetSec = m_targetDurationSec.load(std::memory_order_acquire);
    if (targetSec <= 0) return;

    int elapsed = 0;
    {
        std::lock_guard<std::mutex> tlock(m_timerMutex);
        auto now = std::chrono::steady_clock::now();
        elapsed = static_cast<int>(
            std::chrono::duration_cast<std::chrono::seconds>(now - m_timedStartTime).count()
        );
    }
    elapsed = std::max(0, elapsed);
    int prevElapsed = m_elapsedSec.exchange(std::min(elapsed, targetSec), std::memory_order_acq_rel);

    if (elapsed >= targetSec) {
        if (m_isTimedRunning.exchange(false, std::memory_order_acq_rel)) {
            if (m_hWnd && IsWindow(m_hWnd)) {
                PostMessageW(m_hWnd, WM_APP_BENCHMARK_TIMED_FINISH, 0, 0);
            }
        }
    } else if (elapsed != prevElapsed && m_hWnd && IsWindow(m_hWnd)) {
        RECT rcVerdict = get_verdict_invalidate_rect();
        InvalidateRect(m_hWnd, &rcVerdict, FALSE);
    }
}

void BenchmarkDialog::update_verdict() {
    std::lock_guard<std::mutex> lock(m_itemsMutex);

    int bestFastIdx = -1;
    int bestFastPing = 999999;

    int bestStableIdx = -1;
    float bestJitter = 999999.0f;

    int bestSmartFastIdx = -1;
    int bestSmartFastPing = 999999;

    int bestSmartStableIdx = -1;
    float bestSmartJitter = 999999.0f;

    for (size_t i = 0; i < m_items.size(); ++i) {
        auto& it = m_items[i];
        it.is_fastest = false;
        it.is_most_stable = false;
        it.is_fastest_smart = false;
        it.is_most_stable_smart = false;

        if (it.profile.is_dhcp) continue;
        if (it.avg_ping <= 0 || it.reliability < 50.0f) continue;

        if (it.reliability >= 70.0f && it.avg_ping < bestFastPing) {
            bestFastPing = it.avg_ping;
            bestFastIdx = static_cast<int>(i);
        }
        if (it.reliability >= 85.0f && it.jitter < bestJitter) {
            bestJitter = it.jitter;
            bestStableIdx = static_cast<int>(i);
        }

        if (it.profile.is_smart_dns) {
            if (it.reliability >= 70.0f && it.avg_ping < bestSmartFastPing) {
                bestSmartFastPing = it.avg_ping;
                bestSmartFastIdx = static_cast<int>(i);
            }
            if (it.reliability >= 85.0f && it.jitter < bestSmartJitter) {
                bestSmartJitter = it.jitter;
                bestSmartStableIdx = static_cast<int>(i);
            }
        }
    }

    m_fastestIndex = bestFastIdx;
    m_mostStableIndex = bestStableIdx;
    m_fastestSmartIndex = bestSmartFastIdx;
    m_mostStableSmartIndex = bestSmartStableIdx;

    if (bestFastIdx >= 0) {
        const auto& winner = m_items[static_cast<size_t>(bestFastIdx)];
        m_items[static_cast<size_t>(bestFastIdx)].is_fastest = true;
        std::wstringstream ss;
        ss << utf8_to_wide(winner.profile.name) << L" \u00B7 ср. "
           << winner.avg_ping << L" мс \u00B7 мин. "
           << winner.min_ping << L" мс";
        m_verdictFastest = ss.str();
    } else {
        m_verdictFastest = L"Нет стабильных ответов";
    }

    if (bestStableIdx >= 0) {
        const auto& winner = m_items[static_cast<size_t>(bestStableIdx)];
        m_items[static_cast<size_t>(bestStableIdx)].is_most_stable = true;
        std::wstringstream ss;
        ss << utf8_to_wide(winner.profile.name) << L" \u00B7 \u00B1"
           << static_cast<int>(std::lround(winner.jitter)) << L" мс \u00B7 "
           << static_cast<int>(std::lround(winner.reliability)) << L"%";
        m_verdictStable = ss.str();
    } else {
        m_verdictStable = L"Недостаточно данных";
    }

    if (bestSmartFastIdx >= 0) {
        const auto& winner = m_items[static_cast<size_t>(bestSmartFastIdx)];
        m_items[static_cast<size_t>(bestSmartFastIdx)].is_fastest_smart = true;
        std::wstringstream ss;
        ss << utf8_to_wide(winner.profile.name) << L" \u00B7 ср. "
           << winner.avg_ping << L" мс \u00B7 мин. "
           << winner.min_ping << L" мс";
        m_verdictSmartFastest = ss.str();
    } else {
        m_verdictSmartFastest = L"SmartDNS не ответил";
    }

    if (bestSmartStableIdx >= 0) {
        const auto& winner = m_items[static_cast<size_t>(bestSmartStableIdx)];
        m_items[static_cast<size_t>(bestSmartStableIdx)].is_most_stable_smart = true;
        std::wstringstream ss;
        ss << utf8_to_wide(winner.profile.name) << L" \u00B7 \u00B1"
           << static_cast<int>(std::lround(winner.jitter)) << L" мс \u00B7 "
           << static_cast<int>(std::lround(winner.reliability)) << L"%";
        m_verdictSmartStable = ss.str();
    } else {
        m_verdictSmartStable = L"SmartDNS не ответил";
    }
}

void BenchmarkDialog::start_ping_worker() {
    m_workerRunning.store(true, std::memory_order_release);
    m_isPaused.store(false, std::memory_order_release);

    m_workerThread = std::thread([this]() {
        struct ProbeTarget {
            size_t idx = 0;
            std::string ip;
            std::string doh_template;
            bool isDhcp = false;
        };

        while (m_workerRunning.load(std::memory_order_acquire)) {
            if (m_isPaused.load(std::memory_order_acquire)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(150));
                continue;
            }

            std::string currentDomain;
            {
                std::lock_guard<std::mutex> lock(m_domainMutex);
                currentDomain = m_targetDomain;
            }

            std::vector<ProbeTarget> targets;
            {
                std::lock_guard<std::mutex> lock(m_itemsMutex);
                targets.reserve(m_items.size());
                for (size_t i = 0; i < m_items.size(); ++i) {
                    ProbeTarget pt;
                    pt.idx = i;
                    pt.isDhcp = m_items[i].profile.is_dhcp;
                    pt.ip = select_profile_target_ip(m_items[i].profile);
                    pt.doh_template = m_items[i].doh_template;
                    targets.push_back(std::move(pt));
                }
            }

            if (!targets.empty()) {
                std::vector<int> pings(targets.size(), -1);
                std::atomic<size_t> nextIdx{0};
                size_t workerCount = std::min<size_t>(6, targets.size());
                std::vector<std::thread> pool;
                pool.reserve(workerCount);

                for (size_t w = 0; w < workerCount; ++w) {
                    pool.emplace_back([&]() {
                        while (m_workerRunning.load(std::memory_order_acquire)) {
                            size_t tIdx = nextIdx.fetch_add(1, std::memory_order_relaxed);
                            if (tIdx >= targets.size()) break;
                            const auto& t = targets[tIdx];
                            if (t.isDhcp) {
                                pings[tIdx] = -2;
                            } else {
                                int pingVal = -1;
                                if (!t.ip.empty()) {
                                    pingVal = DnsBenchmark::ping_dns_server_domain(t.ip, currentDomain, 450);
                                }
                                if (pingVal < 0 && !t.doh_template.empty() && m_workerRunning.load(std::memory_order_acquire)) {
                                    pingVal = DnsBenchmark::ping_doh_server_domain(t.doh_template, currentDomain, 2000);
                                    if (pingVal == 0) {
                                        pingVal = 1;
                                    }
                                }
                                pings[tIdx] = pingVal;
                            }
                        }
                    });
                }

                for (auto& th : pool) {
                    if (th.joinable()) th.join();
                }

                if (!m_workerRunning.load(std::memory_order_acquire)) {
                    break;
                }

                {
                    std::lock_guard<std::mutex> lock(m_itemsMutex);
                    for (size_t tIdx = 0; tIdx < targets.size(); ++tIdx) {
                        size_t idx = targets[tIdx].idx;
                        if (idx >= m_items.size()) continue;
                        int ping = pings[tIdx];
                        auto& it = m_items[idx];
                        it.total_queries++;

                        if (ping == -2) {
                            it.current_ping = 0;
                            it.status_text = L"Авто";
                            it.quality_label = L"Провайдер";
                            it.quality = DnsQuality::Fast;
                        } else {
                            it.current_ping = ping;
                            if (ping > 0) {
                                it.success_queries++;
                            }
                            if (it.latency_history.size() >= 32) {
                                it.latency_history.erase(it.latency_history.begin());
                            }
                            it.latency_history.push_back(ping);
                            it.recalculate_stats();

                            if (ping > 0 && ping < 60) {
                                it.status_text = std::to_wstring(ping) + L" мс";
                                it.quality = DnsQuality::Fast;
                                it.quality_label = L"Отличный";
                            } else if (ping >= 60 && ping <= 150) {
                                it.status_text = std::to_wstring(ping) + L" мс";
                                it.quality = DnsQuality::Moderate;
                                it.quality_label = L"Хороший";
                            } else if (ping > 150) {
                                it.status_text = std::to_wstring(ping) + L" мс";
                                it.quality = DnsQuality::SlowOrDown;
                                it.quality_label = L"Медленный";
                            } else {
                                it.status_text = L"Тайм-аут";
                                it.quality = DnsQuality::SlowOrDown;
                                it.quality_label = L"Недоступен";
                            }
                        }
                    }
                }
            }

            update_timed_elapsed();

            if (m_workerRunning.load(std::memory_order_acquire) && m_hWnd && IsWindow(m_hWnd)) {
                PostMessageW(m_hWnd, WM_APP_BENCHMARK_PING_UPDATE, 0, 0);
            }

            for (int s = 0; s < 10 && m_workerRunning.load(std::memory_order_acquire) && !m_isPaused.load(std::memory_order_acquire); ++s) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    });
}

void BenchmarkDialog::stop_ping_worker() {
    m_workerRunning.store(false, std::memory_order_release);
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
}

void BenchmarkDialog::toggle_pause() {
    bool nowPaused = !m_isPaused.load(std::memory_order_acquire);
    {
        std::lock_guard<std::mutex> tlock(m_timerMutex);
        auto now = std::chrono::steady_clock::now();
        if (nowPaused) {
            m_pauseStartTime = now;
        } else {
            m_timedStartTime += (now - m_pauseStartTime);
        }
    }
    m_isPaused.store(nowPaused, std::memory_order_release);

    if (m_hBtnPauseResume && IsWindow(m_hBtnPauseResume)) {
        SetWindowTextW(m_hBtnPauseResume, nowPaused ? L"Продолжить" : L"Пауза");
    }
    if (m_hWnd && IsWindow(m_hWnd)) {
        InvalidateRect(m_hWnd, nullptr, FALSE);
    }
}

void BenchmarkDialog::on_apply() {
    bool applied = false;
    {
        std::lock_guard<std::mutex> lock(m_itemsMutex);
        if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_filteredIndices.size())) {
            size_t realIdx = m_filteredIndices[static_cast<size_t>(m_selectedIndex)];
            if (realIdx < m_items.size()) {
                m_selectedProfileId = m_items[realIdx].profile.id;
                m_finished = true;
                applied = true;
            }
        }
    }
    if (applied) {
        m_workerRunning.store(false, std::memory_order_release);
        if (m_hWnd && IsWindow(m_hWnd)) {
            ShowWindow(m_hWnd, SW_HIDE);
        }
    }
}

void BenchmarkDialog::on_close() {
    m_workerRunning.store(false, std::memory_order_release);
    if (m_hWnd && IsWindow(m_hWnd)) {
        ShowWindow(m_hWnd, SW_HIDE);
    }
    m_finished = true;
}

void BenchmarkDialog::attach_button_effects(HWND hBtn, UINT_PTR subclassId) {
    if (!hBtn) return;
    auto* anim = new ButtonAnimationState();
    SetPropW(hBtn, L"QuickDnsAnim", reinterpret_cast<HANDLE>(anim));
    SetWindowSubclass(hBtn, AnimatedButtonSubclassProc, subclassId, reinterpret_cast<DWORD_PTR>(anim));
}

void BenchmarkDialog::draw_custom_button(DRAWITEMSTRUCT* pDis) {
    if (!pDis) return;

    HDC hdc = pDis->hDC;
    RECT rc = pDis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    int ctlId = pDis->CtlID;

    bool isPrimary = (ctlId == IDC_BTN_BENCHMARK_APPLY);
    bool isDisabled = (pDis->itemState & ODS_DISABLED) != 0;
    bool isFocused = (pDis->itemState & ODS_FOCUS) != 0;

    bool isFilterActive = (ctlId == IDC_BTN_FILTER_ALL && !m_filterOnlySmartDns) ||
                          (ctlId == IDC_BTN_FILTER_SMART && m_filterOnlySmartDns);
    bool isDurActive = (ctlId == IDC_BTN_DUR_10 && m_durationMode == BenchmarkDurationMode::Timed10s) ||
                       (ctlId == IDC_BTN_DUR_30 && m_durationMode == BenchmarkDurationMode::Timed30s) ||
                       (ctlId == IDC_BTN_DUR_60 && m_durationMode == BenchmarkDurationMode::Timed60s) ||
                       (ctlId == IDC_BTN_DUR_CONT && m_durationMode == BenchmarkDurationMode::Continuous);
    bool isChipActive = isFilterActive || isDurActive;
    bool isTimedStartActive = (ctlId == IDC_BTN_BENCHMARK_START_STOP && m_isTimedRunning.load(std::memory_order_acquire));
    bool isPresets = (ctlId == IDC_BTN_BENCHMARK_AI_PRESETS);

    bool isInsideBar = (ctlId == IDC_BTN_BENCHMARK_AI_PRESETS ||
                        ctlId == IDC_BTN_FILTER_ALL || ctlId == IDC_BTN_FILTER_SMART ||
                        ctlId == IDC_BTN_DUR_10 || ctlId == IDC_BTN_DUR_30 ||
                        ctlId == IDC_BTN_DUR_60 || ctlId == IDC_BTN_DUR_CONT ||
                        ctlId == IDC_BTN_BENCHMARK_START_STOP || ctlId == IDC_BTN_BENCHMARK_PAUSE ||
                        ctlId == IDC_BTN_BENCHMARK_RESET);

    auto* anim = reinterpret_cast<ButtonAnimationState*>(GetPropW(pDis->hwndItem, L"QuickDnsAnim"));
    float hoverVal = anim ? anim->hover : 0.0f;
    bool isPressed = (pDis->itemState & ODS_SELECTED) || (anim && anim->isPressed);

    COLORREF parentSurface = isInsideBar ? pal.cardBg : pal.bg;
    ColorPalette ctrlPal = pal;
    COLORREF textColor = pal.btnUtilText;
    bool drawAccentBorder = false;

    if (isDisabled) {
        if (m_uiStyle != UiStyle::LiquidGlass) {
            ctrlPal.cardBg = pal.cardBg;
            ctrlPal.surfaceRaised = pal.cardBg;
        }
        textColor = pal.textDisabled;
    } else if (isPrimary) {
        textColor = pal.btnPrimaryText;
    } else if (isChipActive) {
        float tintAlpha = (m_uiStyle == UiStyle::LiquidGlass)
            ? (m_isDarkMode ? 0.20f : 0.10f)
            : (m_isDarkMode ? 0.16f : 0.12f);
        ctrlPal.btnUtilBg     = BlendOver(pal.accentBlue, pal.surfaceRaised, tintAlpha);
        ctrlPal.btnUtilHover  = BlendOver(pal.accentBlue, pal.surfaceHover, tintAlpha + 0.04f);
        ctrlPal.btnUtilPress  = BlendOver(pal.accentBlue, pal.surfacePress, tintAlpha + 0.06f);
        ctrlPal.btnUtilBorder = BlendOver(pal.accentBlue, pal.cardBg, 0.55f);
        textColor = (m_uiStyle == UiStyle::LiquidGlass)
            ? pal.textPrimary
            : (m_isDarkMode ? pal.textPrimary : pal.accentText);
        drawAccentBorder = true;
    } else if (isTimedStartActive) {
        ctrlPal.btnUtilBg     = pal.surfaceHover;
        ctrlPal.btnUtilHover  = BlendOver(pal.textPrimary, pal.surfaceHover, 0.06f);
        ctrlPal.btnUtilPress  = pal.surfacePress;
        ctrlPal.btnUtilBorder = BlendOver(pal.accentBlue, pal.cardBg, 0.55f);
        textColor = pal.textPrimary;
        drawAccentBorder = true;
    } else if (ctlId == IDC_BTN_BENCHMARK_CLOSE) {
        if (m_uiStyle != UiStyle::LiquidGlass) {
            ctrlPal.btnUtilBg     = pal.bg;
            ctrlPal.btnUtilHover  = pal.surfaceRaised;
            ctrlPal.btnUtilPress  = pal.surfacePress;
            ctrlPal.btnUtilBorder = HairlineOver(pal, pal.bg, 0.08f);
        }
        textColor = pal.textSecondary;
    } else {
        if (m_uiStyle != UiStyle::LiquidGlass) {
            ctrlPal.btnUtilBorder = HairlineOver(pal, parentSurface, 0.08f);
        }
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
    const float dpiScale = dpf(1.0f);
    const float radiusPx = isInsideBar
        ? dpf(NestedRadius(CardRadius(m_uiStyle), static_cast<float>(TOOLBAR_PAD_BASE)))
        : dpf(ControlRadius(m_uiStyle));

    {
        Gdiplus::Graphics g(hdcMem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        if (m_uiStyle == UiStyle::LiquidGlass) {
            RECT rcParent{};
            RECT rcBtnInParent = { 0, 0, w, h };
            if (m_hWnd && IsWindow(m_hWnd) && GetClientRect(m_hWnd, &rcParent)) {
                MapWindowPoints(pDis->hwndItem, m_hWnd, reinterpret_cast<POINT*>(&rcBtnInParent), 2);
                RECT rcCanvasInBtn{
                    rcParent.left - rcBtnInParent.left,
                    rcParent.top - rcBtnInParent.top,
                    rcParent.right - rcBtnInParent.left,
                    rcParent.bottom - rcBtnInParent.top
                };
                PaintWindowCanvas(g, rcCanvasInBtn, pal, m_isDarkMode, m_uiStyle);

                if (isInsideBar) {
                    int marginX = dp(UiMetrics::MARGIN_DIALOG);
                    int contentW = std::max(dp(200), static_cast<int>(rcParent.right - rcParent.left) - (marginX * 2));
                    Gdiplus::RectF rcToolbarInBtn(
                        static_cast<float>(marginX - rcBtnInParent.left) + 0.5f,
                        dpf(static_cast<float>(TOOLBAR_TOP_BASE)) - static_cast<float>(rcBtnInParent.top) + 0.5f,
                        static_cast<float>(contentW) - 1.0f,
                        dpf(static_cast<float>(TOOLBAR_HEIGHT_BASE)) - 1.0f
                    );
                    DrawSurfaceCard(g, rcToolbarInBtn, dpf(CardRadius(m_uiStyle)), pal, m_isDarkMode, m_uiStyle, false, dpiScale);
                }
            } else {
                float normY = isInsideBar ? 0.16f : 0.94f;
                Gdiplus::SolidBrush fallbackBr(ToGdip(isInsideBar ? pal.cardBg : SampleCanvasColor(normY, pal, m_isDarkMode, m_uiStyle)));
                g.FillRectangle(&fallbackBr, 0, 0, w, h);
            }
        } else {
            HBRUSH hbrParentBg = CreateSolidBrush(parentSurface);
            FillRect(hdcMem, &rcLocal, hbrParentBg);
            DeleteObject(hbrParentBg);
        }

        Gdiplus::RectF btnRect(0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
        DrawControlSurface(
            g, btnRect, radiusPx, ctrlPal, m_isDarkMode, m_uiStyle,
            isPrimary, hoverVal > 0.5f, isPressed, isDisabled, hoverVal, dpiScale);

        if (drawAccentBorder && !isDisabled) {
            Gdiplus::GraphicsPath accentPath;
            AddRoundedRect(accentPath, btnRect, radiusPx);
            COLORREF borderCol = LerpColor(
                BlendOver(pal.accentBlue, pal.cardBg, 0.55f),
                pal.accentBlue,
                hoverVal);
            Gdiplus::Pen accentPen(ToGdip(borderCol), dpf(UiMetrics::HAIRLINE_PX));
            g.DrawPath(&accentPen, &accentPath);
        }

        if (isPresets) {
            float chevSize = dpf(4.0f);
            float cx = static_cast<float>(w) - dpf(14.0f);
            float cy = static_cast<float>(h) / 2.0f - dpf(1.5f);
            Gdiplus::Pen chevPen(ToGdip(isDisabled ? pal.textDisabled : pal.textSecondary), dpf(UiMetrics::ICON_STROKE));
            chevPen.SetStartCap(Gdiplus::LineCapRound);
            chevPen.SetEndCap(Gdiplus::LineCapRound);
            chevPen.SetLineJoin(Gdiplus::LineJoinRound);
            Gdiplus::PointF chevPts[3] = {
                Gdiplus::PointF(cx - chevSize, cy),
                Gdiplus::PointF(cx, cy + chevSize),
                Gdiplus::PointF(cx + chevSize, cy)
            };
            g.DrawLines(&chevPen, chevPts, 3);
        }

        if (isFocused && !isDisabled) {
            DrawFocusRing(g, pal, btnRect, radiusPx, dpiScale);
        }
    }

    wchar_t btnText[128] = {};
    GetWindowTextW(pDis->hwndItem, btnText, 128);

    SetBkMode(hdcMem, TRANSPARENT);
    SetTextColor(hdcMem, textColor);
    HFONT hFont = (isPrimary || isChipActive || isTimedStartActive) ? m_hFontSemibold : m_hFontRegular;
    HGDIOBJ oldFont = SelectObject(hdcMem, hFont);

    RECT rcText = rcLocal;
    if (isPresets) {
        rcText.left += dp(UiMetrics::SPACE_12);
        rcText.right -= dp(UiMetrics::SPACE_24);
        DrawTextW(hdcMem, btnText, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        DrawTextW(hdcMem, btnText, -1, &rcText, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    SelectObject(hdcMem, oldFont);
    BitBlt(hdc, rc.left, rc.top, w, h, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
}

void BenchmarkDialog::draw_list_item(Gdiplus::Graphics& g, size_t filteredIdx, int y, int width, int height, bool isSelected, bool isHovered) {
    if (filteredIdx >= m_filteredIndices.size()) return;
    if (!m_gpBodyRegular || !m_gpBodySemibold || !m_gpSmallRegular || !m_gpSmallSemibold || !m_gpMonoPing || !m_gpMonoMeta) return;

    size_t realIdx = m_filteredIndices[filteredIdx];
    if (realIdx >= m_items.size()) return;

    const auto& it = m_items[realIdx];
    auto pal = GetPalette(m_isDarkMode, m_uiStyle);

    const float dpiScale = dpf(1.0f);
    const float padX = dpf(static_cast<float>(UiMetrics::SPACE_16));
    const float radius = dpf(ControlRadius(m_uiStyle));

    Gdiplus::RectF rcCard(0.5f, static_cast<float>(y) + 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
    Gdiplus::GraphicsPath cardPath;
    AddRoundedRect(cardPath, rcCard, radius);

    COLORREF bgCol = isSelected
        ? pal.surfaceRaised
        : (isHovered ? BlendOver(pal.surfaceRaised, pal.cardBg, 0.55f) : pal.cardBg);

    if (m_uiStyle == UiStyle::LiquidGlass) {
        DrawSurfaceCard(g, rcCard, radius, pal, m_isDarkMode, m_uiStyle, isSelected || isHovered, dpiScale);
        if (isSelected) {
            Gdiplus::Pen selPen(ToGdip(pal.accentBlue, m_isDarkMode ? 165 : 185), dpf(UiMetrics::HAIRLINE_PX));
            g.DrawPath(&selPen, &cardPath);
        } else if (isHovered) {
            Gdiplus::Pen hovPen(ToGdip(pal.textPrimary, m_isDarkMode ? 32 : 38), dpf(UiMetrics::HAIRLINE_PX));
            g.DrawPath(&hovPen, &cardPath);
        }
    } else {
        ColorPalette rowPal = pal;
        if (!isSelected && isHovered) {
            rowPal.cardBg = bgCol;
        }
        DrawSurfaceCard(g, rcCard, radius, rowPal, m_isDarkMode, m_uiStyle, isSelected, dpiScale);
        if (isSelected) {
            Gdiplus::Pen selPen(ToGdip(BlendOver(pal.accentBlue, pal.cardBg, 0.55f)), dpf(UiMetrics::HAIRLINE_PX));
            g.DrawPath(&selPen, &cardPath);
        } else if (isHovered) {
            Gdiplus::Pen hovPen(ToGdip(HairlineOver(pal, pal.cardBg, 0.14f)), dpf(UiMetrics::HAIRLINE_PX));
            g.DrawPath(&hovPen, &cardPath);
        }
    }

    if (isSelected) {
        Gdiplus::GraphicsPath selBarPath;
        AddRoundedRect(selBarPath,
            Gdiplus::RectF(dpf(2.0f), static_cast<float>(y) + dpf(8.0f), dpf(3.0f), static_cast<float>(height) - dpf(16.0f)),
            dpf(1.5f));
        Gdiplus::SolidBrush selBarBr(ToGdip(pal.accentBlue));
        g.FillPath(&selBarBr, &selBarPath);
    }

    if (isSelected && m_listFocused) {
        DrawFocusRing(g, pal, rcCard, radius, dpiScale);
    }

    // Signature 6px flat status node dot (no glow halo)
    float dotDiam = dpf(static_cast<float>(UiMetrics::STATUS_DOT));
    float dotR = dotDiam * 0.5f;
    float dotX = padX + dotR;
    float dotY = static_cast<float>(y) + static_cast<float>(height) * 0.5f;

    Gdiplus::Color dotColor;
    if (it.profile.is_dhcp) {
        dotColor = ToGdip(pal.accentBlue);
    } else if (it.current_ping > 0 && it.current_ping < 60) {
        dotColor = ToGdip(pal.accentGreen);
    } else if (it.current_ping >= 60 && it.current_ping <= 150) {
        dotColor = ToGdip(pal.accentAmber);
    } else if (it.current_ping > 150 || (it.current_ping <= 0 && !it.latency_history.empty())) {
        dotColor = ToGdip(pal.accentRed);
    } else {
        dotColor = ToGdip(pal.textMuted);
    }
    Gdiplus::SolidBrush dotBr(dotColor);
    g.FillEllipse(&dotBr, dotX - dotR, dotY - dotR, dotDiam, dotDiam);

    // Fixed column geometry aligned with column header bar
    const float traceW    = dpf(120.0f);
    const float traceX    = static_cast<float>(width) - padX - traceW;
    const float pingColW  = dpf(124.0f);
    const float pingColX  = traceX - dpf(16.0f) - pingColW;
    const float textLeft  = padX + dotDiam + dpf(12.0f);
    const float maxNameColW = std::max(dpf(80.0f), pingColX - dpf(16.0f) - textLeft);

    Gdiplus::SolidBrush textPriBr(ToGdip(pal.textPrimary));
    Gdiplus::SolidBrush textSecBr(ToGdip(pal.textSecondary));
    Gdiplus::SolidBrush textMutBr(ToGdip(pal.textMuted));

    Gdiplus::StringFormat fmtLeft;
    fmtLeft.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmtLeft.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat fmtRight;
    fmtRight.SetAlignment(Gdiplus::StringAlignmentFar);
    fmtRight.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    // Row line 1: Profile Name + at most quiet metadata / single winner label
    std::wstring pName = utf8_to_wide(it.profile.name);
    Gdiplus::RectF nameBounds;
    g.MeasureString(pName.c_str(), -1, m_gpBodySemibold.get(), Gdiplus::PointF(0.0f, 0.0f), &nameBounds);
    float drawNameW = std::min(nameBounds.Width + dpf(4.0f), maxNameColW);
    g.DrawString(pName.c_str(), -1, m_gpBodySemibold.get(),
        Gdiplus::RectF(textLeft, static_cast<float>(y) + dpf(8.0f), drawNameW, dpf(20.0f)), &fmtLeft, &textPriBr);

    float tagX = textLeft + drawNameW + dpf(8.0f);
    float tagMaxX = textLeft + maxNameColW;

    auto drawQuietTag = [&](const wchar_t* text, COLORREF fg, COLORREF bg, bool accentTint) {
        Gdiplus::RectF tb;
        g.MeasureString(text, -1, m_gpSmallRegular.get(), Gdiplus::PointF(0.0f, 0.0f), &tb);
        float pillW = tb.Width + dpf(8.0f);
        float pillH = dpf(16.0f);
        if (tagX + pillW > tagMaxX) return;

        Gdiplus::RectF pillRc(tagX, static_cast<float>(y) + dpf(10.0f), pillW, pillH);
        Gdiplus::GraphicsPath pillPath;
        AddRoundedRect(pillPath, pillRc, dpf(TagRadius(m_uiStyle)));
        Gdiplus::SolidBrush pillBr(ToGdip(bg));
        g.FillPath(&pillBr, &pillPath);
        if (accentTint) {
            Gdiplus::Pen pillPen(ToGdip(fg, 70), dpf(UiMetrics::HAIRLINE_PX));
            g.DrawPath(&pillPen, &pillPath);
        } else {
            Gdiplus::Pen pillPen(HairlineGdipColor(pal), dpf(UiMetrics::HAIRLINE_PX));
            g.DrawPath(&pillPen, &pillPath);
        }
        Gdiplus::SolidBrush txtBr(ToGdip(fg));
        g.DrawString(text, -1, m_gpSmallRegular.get(),
            Gdiplus::PointF(tagX + dpf(4.0f), static_cast<float>(y) + dpf(10.0f)), &txtBr);
        tagX += pillW + dpf(4.0f);
    };

    const float tagBlend = (m_uiStyle == UiStyle::LiquidGlass)
        ? (m_isDarkMode ? 0.14f : 0.08f)
        : 0.12f;

    if (it.profile.id == m_currentActiveId) {
        drawQuietTag(L"Текущий", pal.accentText, BlendOver(pal.accentBlue, bgCol, tagBlend), true);
    }
    if (it.profile.is_smart_dns) {
        drawQuietTag(L"SmartDNS", pal.textSecondary, pal.surfaceRaised, false);
    }
    if (it.is_fastest_smart || it.is_fastest) {
        drawQuietTag(L"Быстрый", pal.accentGreen, BlendOver(pal.accentGreen, bgCol, tagBlend), true);
    } else if (it.is_most_stable_smart || it.is_most_stable) {
        drawQuietTag(L"Стабильный", pal.accentText, BlendOver(pal.accentBlue, bgCol, tagBlend), true);
    }

    // Row line 2: Tabular monospace endpoint + avg/min/jitter summary
    std::wstring subInfo;
    if (it.profile.is_dhcp) {
        subInfo = L"DHCP роутера или провайдера";
    } else {
        std::string dispIp = select_profile_target_ip(it.profile);
        if (!dispIp.empty()) {
            subInfo = utf8_to_wide(dispIp);
        } else if (!it.doh_template.empty()) {
            subInfo = utf8_to_wide(it.doh_template);
        } else {
            subInfo = L"—";
        }
        if (it.avg_ping > 0) {
            std::wstringstream ss;
            ss << L"  \u00B7  ср. " << it.avg_ping << L" мс  \u00B7  мин. " << it.min_ping << L" мс  \u00B7  \u00B1"
               << static_cast<int>(std::lround(it.jitter)) << L" мс";
            subInfo += ss.str();
        } else if (!it.profile.unblocked_summary.empty() && it.profile.is_smart_dns) {
            subInfo += L"  \u00B7  " + utf8_to_wide(it.profile.unblocked_summary);
        }
    }
    g.DrawString(subInfo.c_str(), -1, m_gpMonoMeta.get(),
        Gdiplus::RectF(textLeft, static_cast<float>(y) + dpf(28.0f), maxNameColW, dpf(16.0f)), &fmtLeft, &textMutBr);

    // Column 2: Right-aligned tabular monospace latency + reliability
    std::wstring pingValStr;
    Gdiplus::Color pingTextColor;
    if (it.profile.is_dhcp) {
        pingValStr = L"Авто";
        pingTextColor = ToGdip(pal.accentText);
    } else if (it.current_ping > 0) {
        pingValStr = std::to_wstring(it.current_ping) + L" мс";
        pingTextColor = dotColor;
    } else if (it.current_ping == -1 && it.latency_history.empty()) {
        pingValStr = L"Опрос";
        pingTextColor = ToGdip(pal.textMuted);
    } else {
        pingValStr = L"Тайм-аут";
        pingTextColor = ToGdip(pal.accentRed);
    }

    Gdiplus::SolidBrush pingTextBr(pingTextColor);
    g.DrawString(pingValStr.c_str(), -1, m_gpMonoPing.get(),
        Gdiplus::RectF(pingColX, static_cast<float>(y) + dpf(8.0f), pingColW, dpf(20.0f)), &fmtRight, &pingTextBr);

    std::wstring qualStr = it.quality_label;
    if (it.total_queries > 1 && !it.profile.is_dhcp) {
        qualStr += L" \u00B7 " + std::to_wstring(static_cast<int>(std::lround(it.reliability))) + L"%";
    }
    g.DrawString(qualStr.c_str(), -1, m_gpSmallRegular.get(),
        Gdiplus::RectF(pingColX, static_cast<float>(y) + dpf(28.0f), pingColW, dpf(16.0f)), &fmtRight, &textSecBr);

    // Column 3: Frameless 1.25px hairline latency trace (no inner box, no glow halo, no polygon wash)
    const float traceTop    = static_cast<float>(y) + dpf(12.0f);
    const float traceBottom = static_cast<float>(y) + static_cast<float>(height) - dpf(12.0f);
    const float traceH      = std::max(dpf(8.0f), traceBottom - traceTop);

    Gdiplus::Pen basePen(HairlineGdipColor(pal, 18), dpf(1.0f));
    g.DrawLine(&basePen, traceX, traceBottom, traceX + traceW, traceBottom);

    const bool highlight = isSelected || it.is_fastest || it.is_fastest_smart || it.profile.id == m_currentActiveId;
    DrawLatencyTrace(g, it.latency_history, Gdiplus::RectF(traceX, traceTop, traceW, traceH),
                     highlight ? ToGdip(pal.accentBlue) : ToGdip(pal.textMuted, 200),
                     dpf(1.25f), dpf(2.0f), false);
}

LRESULT CALLBACK BenchmarkDialog::dialog_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    BenchmarkDialog* pThis = nullptr;
    if (uMsg == WM_NCCREATE) {
        auto* pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
        pThis = reinterpret_cast<BenchmarkDialog*>(pCreate->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
        pThis->m_hWnd = hWnd;
    } else {
        pThis = reinterpret_cast<BenchmarkDialog*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->handle_message(hWnd, uMsg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT BenchmarkDialog::handle_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_GETMINMAXINFO: {
        auto* pMMI = reinterpret_cast<MINMAXINFO*>(lParam);
        RECT rcMin = { 0, 0, dp(DIALOG_MIN_WIDTH), dp(DIALOG_MIN_HEIGHT) };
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

    case WM_TIMER: {
        if (wParam == ID_TIMER_BENCHMARK_CLOCK) {
            update_timed_elapsed();
            return 0;
        }
        break;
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

        {
            Gdiplus::Graphics g(hdcMem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            PaintWindowCanvas(g, rc, pal, m_isDarkMode, m_uiStyle);

            if (m_gpHeaderTitle && m_gpBodyRegular && m_gpBodySemibold && m_gpSmallRegular && m_gpSmallSemibold) {
                const float dpiScale = dpf(1.0f);
                const float cardRadius = dpf(CardRadius(m_uiStyle));
                int marginX = dp(UiMetrics::MARGIN_DIALOG);
                int contentW = std::max(dp(200), w - (marginX * 2));

                Gdiplus::SolidBrush textPriBr(ToGdip(pal.textPrimary));
                Gdiplus::SolidBrush textSecBr(ToGdip(pal.textSecondary));
                Gdiplus::SolidBrush textMutBr(ToGdip(pal.textMuted));

                Gdiplus::StringFormat fmtSingle;
                fmtSingle.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                fmtSingle.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                Gdiplus::StringFormat fmtRight;
                fmtRight.SetAlignment(Gdiplus::StringAlignmentFar);
                fmtRight.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                g.DrawString(L"Тест скорости и стабильности DNS", -1, m_gpHeaderTitle.get(),
                    Gdiplus::PointF(static_cast<float>(marginX), dpf(16.0f)), &textPriBr);
                g.DrawString(L"Сравнение времени отклика и стабильности DNS для выбранного сайта",
                    -1, m_gpSmallRegular.get(),
                    Gdiplus::RectF(static_cast<float>(marginX), dpf(40.0f), static_cast<float>(contentW), dpf(16.0f)),
                    &fmtSingle, &textSecBr);

                // Unified Control Toolbar Panel
                Gdiplus::RectF rcToolbar(
                    static_cast<float>(marginX) + 0.5f,
                    dpf(static_cast<float>(TOOLBAR_TOP_BASE)) + 0.5f,
                    static_cast<float>(contentW) - 1.0f,
                    dpf(static_cast<float>(TOOLBAR_HEIGHT_BASE)) - 1.0f
                );
                DrawSurfaceCard(g, rcToolbar, cardRadius, pal, m_isDarkMode, m_uiStyle, false, dpiScale);

                // Subtle inner horizontal divider between Row 1 and Row 2
                Gdiplus::Pen hairlinePen(HairlineGdipColor(pal), dpf(UiMetrics::HAIRLINE_PX));
                float dividerY = dpf(static_cast<float>(TOOLBAR_TOP_BASE + TOOLBAR_HEIGHT_BASE / 2));
                g.DrawLine(&hairlinePen,
                    static_cast<float>(marginX) + dpf(12.0f), dividerY,
                    static_cast<float>(marginX + contentW) - dpf(12.0f), dividerY);

                g.DrawString(L"Сайт", -1, m_gpSmallRegular.get(),
                    Gdiplus::PointF(static_cast<float>(marginX + dp(UiMetrics::SPACE_16)), dpf(static_cast<float>(TOOLBAR_ROW1_Y_BASE + 8))),
                    &textMutBr);

                // Rounded Domain input container harmonized with WM_CTLCOLOREDIT
                {
                    float ctrlRadius = dpf(NestedRadius(CardRadius(m_uiStyle), static_cast<float>(TOOLBAR_PAD_BASE)));
                    Gdiplus::RectF domRc(
                        static_cast<float>(m_domainBoxRect.left) + 0.5f,
                        static_cast<float>(m_domainBoxRect.top) + 0.5f,
                        static_cast<float>(std::max<LONG>(20, m_domainBoxRect.right - m_domainBoxRect.left)) - 1.0f,
                        static_cast<float>(std::max<LONG>(16, m_domainBoxRect.bottom - m_domainBoxRect.top)) - 1.0f
                    );
                    Gdiplus::GraphicsPath domPath;
                    AddRoundedRect(domPath, domRc, ctrlRadius);
                    COLORREF inputBg = (m_uiStyle == UiStyle::LiquidGlass) ? pal.surfaceRaised : pal.bgDeep;
                    Gdiplus::SolidBrush domBgBr(ToGdip(inputBg));
                    g.FillPath(&domBgBr, &domPath);

                    if (m_uiStyle == UiStyle::LiquidGlass) {
                        Gdiplus::Pen domBorderPen(
                            m_domainEditHovered ? ToGdip(pal.textPrimary, m_isDarkMode ? 48 : 56) : ToGdip(pal.btnUtilBorder),
                            dpf(UiMetrics::HAIRLINE_PX));
                        g.DrawPath(&domBorderPen, &domPath);
                    } else if (!m_domainEditFocused) {
                        Gdiplus::Color domBorderCol = m_domainEditHovered ? HairlineGdipColor(pal, 40) : HairlineGdipColor(pal);
                        Gdiplus::Pen domBorderPen(domBorderCol, dpf(UiMetrics::HAIRLINE_PX));
                        g.DrawPath(&domBorderPen, &domPath);
                    }

                    if (m_domainEditFocused) {
                        DrawFocusRing(g, pal, domRc, ctrlRadius, dpiScale);
                    }
                }

                g.DrawString(L"Тест", -1, m_gpSmallRegular.get(),
                    Gdiplus::PointF(static_cast<float>(marginX + dp(UiMetrics::SPACE_16)), dpf(static_cast<float>(TOOLBAR_ROW2_Y_BASE + 8))),
                    &textMutBr);

                // Status & Dual Verdict Card
                Gdiplus::RectF rcVerdict(
                    static_cast<float>(marginX) + 0.5f,
                    dpf(static_cast<float>(VERDICT_TOP_BASE)) + 0.5f,
                    static_cast<float>(contentW) - 1.0f,
                    dpf(static_cast<float>(VERDICT_HEIGHT_BASE)) - 1.0f
                );
                DrawSurfaceCard(g, rcVerdict, cardRadius, pal, m_isDarkMode, m_uiStyle, false, dpiScale);

            std::wstring currentDomainWide;
            {
                std::lock_guard<std::mutex> lock(m_domainMutex);
                currentDomainWide = utf8_to_wide(m_targetDomain);
            }

            bool isTimed = m_isTimedRunning.load(std::memory_order_acquire);
            bool isPaused = m_isPaused.load(std::memory_order_acquire);
            int totalSec = m_targetDurationSec.load(std::memory_order_acquire);
            if (totalSec <= 0) totalSec = 30;
            int elapsedSec = m_elapsedSec.load(std::memory_order_acquire);

            bool timedDone = false;
            std::wstring vSmartFastest;
            std::wstring vFastest;
            {
                std::lock_guard<std::mutex> lock(m_itemsMutex);
                timedDone = m_timedFinished;
                vSmartFastest = m_verdictSmartFastest;
                vFastest = m_verdictFastest;
            }

            float cardPadX = static_cast<float>(marginX + dp(UiMetrics::CARD_PAD));
            float cardInnerW = static_cast<float>(std::max(dp(40), contentW - (dp(UiMetrics::CARD_PAD) * 2)));

            if (isTimed) {
                std::wstring testMsg = L"Замер " + currentDomainWide + L" \u00B7 " +
                    std::to_wstring(elapsedSec) + L" из " + std::to_wstring(totalSec) + L" с";
                if (isPaused) {
                    testMsg += L" (пауза)";
                }
                g.DrawString(testMsg.c_str(), -1, m_gpBodySemibold.get(),
                    Gdiplus::RectF(cardPadX, dpf(static_cast<float>(VERDICT_TOP_BASE + 8)), cardInnerW, dpf(20.0f)),
                    &fmtSingle, &textPriBr);

                float progY = dpf(static_cast<float>(VERDICT_TOP_BASE + 36));
                float progH = dpf(4.0f);

                Gdiplus::RectF rcTrack(cardPadX, progY, cardInnerW, progH);
                Gdiplus::GraphicsPath trackPath;
                AddRoundedRect(trackPath, rcTrack, dpf(2.0f));
                COLORREF trackCol = (m_uiStyle == UiStyle::LiquidGlass) ? pal.bgDeep : pal.surfaceRaised;
                Gdiplus::SolidBrush trackBg(ToGdip(trackCol));
                g.FillPath(&trackBg, &trackPath);

                float ratio = std::clamp(static_cast<float>(elapsedSec) / static_cast<float>(totalSec), 0.0f, 1.0f);
                if (ratio > 0.01f) {
                    float fillW = std::max(dpf(8.0f), cardInnerW * ratio);
                    Gdiplus::RectF rcFill(cardPadX, progY, fillW, progH);
                    Gdiplus::GraphicsPath fillPath;
                    AddRoundedRect(fillPath, rcFill, dpf(2.0f));
                    Gdiplus::SolidBrush fillBr(ToGdip(pal.accentBlue));
                    g.FillPath(&fillBr, &fillPath);
                }
            } else if (timedDone && (!vSmartFastest.empty() || !vFastest.empty())) {
                float halfW = cardInnerW * 0.5f;

                Gdiplus::SolidBrush greenTextBr(ToGdip(pal.accentGreen));
                g.DrawString(L"Лучший SmartDNS", -1, m_gpSmallSemibold.get(),
                    Gdiplus::PointF(cardPadX, dpf(static_cast<float>(VERDICT_TOP_BASE + 8))), &greenTextBr);
                g.DrawString(vSmartFastest.c_str(), -1, m_gpSmallRegular.get(),
                    Gdiplus::RectF(cardPadX, dpf(static_cast<float>(VERDICT_TOP_BASE + 28)), halfW - dpf(12.0f), dpf(18.0f)),
                    &fmtSingle, &textPriBr);

                Gdiplus::SolidBrush accentTextBr(ToGdip(pal.accentText));
                g.DrawString(L"Быстрейший среди всех", -1, m_gpSmallSemibold.get(),
                    Gdiplus::PointF(cardPadX + halfW, dpf(static_cast<float>(VERDICT_TOP_BASE + 8))), &accentTextBr);
                g.DrawString(vFastest.c_str(), -1, m_gpSmallRegular.get(),
                    Gdiplus::RectF(cardPadX + halfW, dpf(static_cast<float>(VERDICT_TOP_BASE + 28)), halfW, dpf(18.0f)),
                    &fmtSingle, &textPriBr);
            } else {
                std::wstring readyMsg = L"Домен: " + currentDomainWide + L"  \u00B7  " +
                    (isPaused ? L"мониторинг на паузе" : L"автоопрос, интервал 1 с");
                g.DrawString(readyMsg.c_str(), -1, m_gpBodySemibold.get(),
                    Gdiplus::RectF(cardPadX, dpf(static_cast<float>(VERDICT_TOP_BASE + 8)), cardInnerW, dpf(20.0f)),
                    &fmtSingle, &textPriBr);

                std::wstring hintMsg = L"Нажмите «Старт» для замера стабильности и выбора лучшего SmartDNS или выберите сервер из списка";
                g.DrawString(hintMsg.c_str(), -1, m_gpSmallRegular.get(),
                    Gdiplus::RectF(cardPadX, dpf(static_cast<float>(VERDICT_TOP_BASE + 32)), cardInnerW, dpf(16.0f)),
                    &fmtSingle, &textSecBr);
            }

            // Column Header Strip aligned with list row columns
            {
                bool needScroll = false;
                {
                    std::lock_guard<std::mutex> lock(m_itemsMutex);
                    int listAvailH = std::max(dp(80), h - dp(LIST_TOP_BASE) - dp(FOOTER_BTN_H_BASE) - dp(FOOTER_MARGIN_BOTTOM_BASE) - dp(FOOTER_GAP_BASE));
                    needScroll = (static_cast<int>(m_filteredIndices.size()) * get_row_step()) > listAvailH;
                }
                float itemW = needScroll
                    ? static_cast<float>(std::max(dp(180), contentW - dp(UiMetrics::SCROLL_RESERVE)))
                    : static_cast<float>(contentW);
                float padX = dpf(static_cast<float>(UiMetrics::SPACE_16));
                float textLeft = static_cast<float>(marginX) + padX + dpf(static_cast<float>(UiMetrics::STATUS_DOT)) + dpf(12.0f);
                float traceW = dpf(120.0f);
                float traceX = static_cast<float>(marginX) + itemW - padX - traceW;
                float pingColW = dpf(124.0f);
                float pingColX = traceX - dpf(16.0f) - pingColW;
                float hdrY = dpf(static_cast<float>(COL_HEADER_TOP_BASE));

                g.DrawString(L"DNS-сервер", -1, m_gpSmallRegular.get(),
                    Gdiplus::PointF(textLeft, hdrY), &textMutBr);
                g.DrawString(L"Отклик", -1, m_gpSmallRegular.get(),
                    Gdiplus::RectF(pingColX, hdrY, pingColW, dpf(16.0f)), &fmtRight, &textMutBr);
                g.DrawString(L"История", -1, m_gpSmallRegular.get(),
                    Gdiplus::RectF(traceX, hdrY, traceW, dpf(16.0f)), &fmtRight, &textMutBr);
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

    case WM_APP_BENCHMARK_PING_UPDATE: {
        RECT rcVerdict = get_verdict_invalidate_rect();
        InvalidateRect(hWnd, &rcVerdict, FALSE);
        if (m_hListWnd && IsWindow(m_hListWnd)) {
            InvalidateRect(m_hListWnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_APP_BENCHMARK_TIMED_FINISH: {
        stop_timed_test(true);
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == IDC_BTN_BENCHMARK_START_STOP) {
            if (m_isTimedRunning.load(std::memory_order_acquire)) {
                stop_timed_test(false);
            } else {
                start_timed_test();
            }
            return 0;
        }

        if (id == IDC_BTN_BENCHMARK_RESET) {
            reset_all_stats();
            return 0;
        }

        if (id == IDC_BTN_BENCHMARK_AI_PRESETS) {
            show_ai_presets_menu();
            return 0;
        }

        if (id == IDC_BTN_FILTER_ALL) {
            set_filter_smart_only(false);
            return 0;
        }

        if (id == IDC_BTN_FILTER_SMART) {
            set_filter_smart_only(true);
            return 0;
        }

        if (id == IDC_BTN_DUR_10) {
            set_duration_mode(BenchmarkDurationMode::Timed10s);
            return 0;
        }

        if (id == IDC_BTN_DUR_30) {
            set_duration_mode(BenchmarkDurationMode::Timed30s);
            return 0;
        }

        if (id == IDC_BTN_DUR_60) {
            set_duration_mode(BenchmarkDurationMode::Timed60s);
            return 0;
        }

        if (id == IDC_BTN_DUR_CONT) {
            set_duration_mode(BenchmarkDurationMode::Continuous);
            return 0;
        }

        if (id == IDC_EDIT_BENCHMARK_DOMAIN && code == EN_CHANGE) {
            wchar_t buf[256] = {};
            GetWindowTextW(m_hEditDomain, buf, _countof(buf));
            {
                std::lock_guard<std::mutex> lock(m_domainMutex);
                m_targetDomain = DnsBenchmark::sanitize_domain(wide_to_utf8(buf));
            }
            return 0;
        }

        if (id == IDC_BTN_BENCHMARK_APPLY) {
            on_apply();
            return 0;
        }

        if (id == IDC_BTN_BENCHMARK_APPLY_SMART) {
            bool applied = false;
            {
                std::lock_guard<std::mutex> lock(m_itemsMutex);
                int targetIdx = (m_fastestSmartIndex >= 0) ? m_fastestSmartIndex : m_mostStableSmartIndex;
                if (targetIdx >= 0 && targetIdx < static_cast<int>(m_items.size())) {
                    m_selectedProfileId = m_items[static_cast<size_t>(targetIdx)].profile.id;
                    m_finished = true;
                    applied = true;
                } else {
                    for (const auto& item : m_items) {
                        if (item.profile.is_smart_dns) {
                            m_selectedProfileId = item.profile.id;
                            m_finished = true;
                            applied = true;
                            break;
                        }
                    }
                }
            }
            if (applied) {
                m_workerRunning.store(false, std::memory_order_release);
                if (m_hWnd && IsWindow(m_hWnd)) {
                    ShowWindow(m_hWnd, SW_HIDE);
                }
            }
            return 0;
        }

        if (id == IDC_BTN_BENCHMARK_PAUSE) {
            toggle_pause();
            return 0;
        }

        if (id == IDC_BTN_BENCHMARK_CLOSE || id == IDCANCEL) {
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

    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        auto pal = GetPalette(m_isDarkMode, m_uiStyle);
        SetTextColor(hdc, pal.textPrimary);
        SetBkMode(hdc, TRANSPARENT);
        return reinterpret_cast<INT_PTR>(m_hbrBg);
    }

    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        auto pal = GetPalette(m_isDarkMode, m_uiStyle);
        COLORREF inputBg = (m_uiStyle == UiStyle::LiquidGlass) ? pal.surfaceRaised : pal.bgDeep;
        SetBkMode(hdc, OPAQUE);
        SetTextColor(hdc, pal.textPrimary);
        SetBkColor(hdc, inputBg);
        return reinterpret_cast<INT_PTR>(m_hbrInput);
    }

    case WM_CLOSE: {
        on_close();
        return 0;
    }

    case WM_NCDESTROY: {
        KillTimer(hWnd, ID_TIMER_BENCHMARK_CLOCK);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0);
        m_hWnd = nullptr;
        m_finished = true;
        return 0;
    }
    }

    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK BenchmarkDialog::list_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    BenchmarkDialog* pThis = nullptr;
    if (uMsg == WM_NCCREATE) {
        auto* pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
        pThis = reinterpret_cast<BenchmarkDialog*>(pCreate->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    } else {
        pThis = reinterpret_cast<BenchmarkDialog*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->handle_list_message(hWnd, uMsg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT BenchmarkDialog::handle_list_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_SETFOCUS:
        m_listFocused = true;
        InvalidateRect(hWnd, nullptr, FALSE);
        return 0;

    case WM_KILLFOCUS:
        m_listFocused = false;
        InvalidateRect(hWnd, nullptr, FALSE);
        return 0;

    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;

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

            RECT rcParent{};
            if (m_uiStyle == UiStyle::LiquidGlass && m_hWnd && IsWindow(m_hWnd) && GetClientRect(m_hWnd, &rcParent)) {
                RECT rcListInParent = rc;
                MapWindowPoints(hWnd, m_hWnd, reinterpret_cast<POINT*>(&rcListInParent), 2);
                RECT rcCanvas{
                    rcParent.left - rcListInParent.left,
                    rcParent.top - rcListInParent.top,
                    rcParent.right - rcListInParent.left,
                    rcParent.bottom - rcListInParent.top
                };
                PaintWindowCanvas(g, rcCanvas, pal, m_isDarkMode, m_uiStyle);
            } else {
                PaintWindowCanvas(g, rc, pal, m_isDarkMode, m_uiStyle);
            }

            std::lock_guard<std::mutex> lock(m_itemsMutex);
            int rowHeight = get_row_height();
            int rowStep = get_row_step();
            int totalItems = static_cast<int>(m_filteredIndices.size());
            int totalContentHeight = totalItems * rowStep;
            bool needScroll = totalContentHeight > h;
            int maxScroll = needScroll ? (totalContentHeight - h) : 0;
            m_scrollOffset = std::clamp(m_scrollOffset, 0, maxScroll);

            int scrollBarW = dp(UiMetrics::SCROLL_THUMB);
            int scrollBarMarginRight = dp(UiMetrics::SPACE_4);
            int scrollReserve = dp(UiMetrics::SCROLL_RESERVE);
            int itemW = needScroll ? std::max(dp(180), w - scrollReserve) : w;

            if (totalItems == 0) {
                Gdiplus::SolidBrush emptyBr(ToGdip(pal.textMuted));
                Gdiplus::StringFormat fmtCenter;
                fmtCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
                fmtCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                if (m_gpBodyRegular) {
                    g.DrawString(L"Нет подходящих DNS-серверов для выбранного фильтра", -1, m_gpBodyRegular.get(),
                        Gdiplus::RectF(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)), &fmtCenter, &emptyBr);
                }
            }

            for (int i = 0; i < totalItems; ++i) {
                int y = i * rowStep - m_scrollOffset;
                if (y + rowHeight < 0 || y > h) continue;

                bool isSelected = (i == m_selectedIndex);
                bool isHovered = (i == m_hoveredIndex);
                draw_list_item(g, static_cast<size_t>(i), y, itemW, rowHeight, isSelected, isHovered);
            }

            if (needScroll) {
                float sbX = static_cast<float>(w - scrollBarMarginRight - scrollBarW);
                float sbY = dpf(static_cast<float>(UiMetrics::SPACE_4));
                float sbH = std::max(dpf(20.0f), static_cast<float>(h) - dpf(static_cast<float>(UiMetrics::SPACE_8)));
                float sbRadius = dpf(UiMetrics::RADIUS_SCROLL);

                Gdiplus::SolidBrush trackBr(ToGdip(pal.textPrimary, 14));
                Gdiplus::GraphicsPath trackPath;
                AddRoundedRect(trackPath, Gdiplus::RectF(sbX, sbY, static_cast<float>(scrollBarW), sbH), sbRadius);
                g.FillPath(&trackBr, &trackPath);

                float thumbH = std::min(sbH, std::max(dpf(32.0f), (static_cast<float>(h) / static_cast<float>(totalContentHeight)) * sbH));
                float scrollRatio = (maxScroll > 0) ? (static_cast<float>(m_scrollOffset) / static_cast<float>(maxScroll)) : 0.0f;
                float thumbY = sbY + scrollRatio * (sbH - thumbH);

                Gdiplus::Color thumbColor;
                if (m_isDraggingScroll) {
                    thumbColor = ToGdip(pal.textSecondary, 180);
                } else if (m_scrollThumbHovered) {
                    thumbColor = ToGdip(pal.textMuted, 170);
                } else {
                    thumbColor = ToGdip(pal.textMuted, 100);
                }

                Gdiplus::SolidBrush thumbBr(thumbColor);
                Gdiplus::GraphicsPath thumbPath;
                AddRoundedRect(thumbPath, Gdiplus::RectF(sbX, thumbY, static_cast<float>(scrollBarW), thumbH), sbRadius);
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
            std::lock_guard<std::mutex> lock(m_itemsMutex);
            totalItems = static_cast<int>(m_filteredIndices.size());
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
            std::lock_guard<std::mutex> lock(m_itemsMutex);
            int totalItems = static_cast<int>(m_filteredIndices.size());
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
                    changed = true;
                }
            }
        }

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

        bool applied = false;
        {
            std::lock_guard<std::mutex> lock(m_itemsMutex);
            int totalItems = static_cast<int>(m_filteredIndices.size());
            bool needScroll = (totalItems * rowStep) > h;
            if (!needScroll || mx < w - scrollReserve) {
                int contentY = my + m_scrollOffset;
                int idx = (contentY >= 0) ? (contentY / rowStep) : -1;
                if (idx >= 0 && idx < totalItems) {
                    m_selectedIndex = idx;
                    size_t realIdx = m_filteredIndices[static_cast<size_t>(idx)];
                    if (realIdx < m_items.size()) {
                        m_selectedProfileId = m_items[realIdx].profile.id;
                        m_finished = true;
                        applied = true;
                    }
                }
            }
        }
        if (applied) {
            m_workerRunning.store(false, std::memory_order_release);
            if (m_hWnd && IsWindow(m_hWnd)) {
                ShowWindow(m_hWnd, SW_HIDE);
            }
        }
        return 0;
    }

    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        if ((delta > 0 && m_wheelAccum < 0) || (delta < 0 && m_wheelAccum > 0)) {
            m_wheelAccum = 0;
        }
        int stepPx = std::max(1, get_row_step());
        m_wheelAccum += delta * stepPx;
        int movePx = m_wheelAccum / WHEEL_DELTA;
        m_wheelAccum %= WHEEL_DELTA;
        if (movePx != 0) {
            RECT rc{};
            GetClientRect(hWnd, &rc);
            int totalH = 0;
            {
                std::lock_guard<std::mutex> lock(m_itemsMutex);
                totalH = static_cast<int>(m_filteredIndices.size()) * stepPx;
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

        int totalItems = 0;
        {
            std::lock_guard<std::mutex> lock(m_itemsMutex);
            totalItems = static_cast<int>(m_filteredIndices.size());
        }

        if (wParam == VK_UP) {
            if (totalItems <= 0) return 0;
            m_selectedIndex = std::clamp(m_selectedIndex - 1, 0, totalItems - 1);
            int targetY = m_selectedIndex * rowStep;
            if (targetY < m_scrollOffset) m_scrollOffset = targetY;
            InvalidateRect(hWnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_DOWN) {
            if (totalItems <= 0) return 0;
            m_selectedIndex = std::clamp(m_selectedIndex + 1, 0, totalItems - 1);
            int targetY = (m_selectedIndex + 1) * rowStep;
            if (targetY > m_scrollOffset + clientH) {
                m_scrollOffset = targetY - clientH;
            }
            InvalidateRect(hWnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_PRIOR) {
            if (totalItems <= 0) return 0;
            m_scrollOffset = std::max(0, m_scrollOffset - clientH);
            InvalidateRect(hWnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == VK_NEXT) {
            if (totalItems <= 0) return 0;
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
        int totalItems = 0;
        {
            std::lock_guard<std::mutex> lock(m_itemsMutex);
            totalItems = static_cast<int>(m_filteredIndices.size());
        }
        bool needScroll = (totalItems * get_row_step()) > (rc.bottom - rc.top);
        if (needScroll && pt.x >= (rc.right - rc.left - dp(UiMetrics::SCROLL_RESERVE))) {
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        } else {
            int contentY = pt.y + m_scrollOffset;
            int idx = (contentY >= 0) ? (contentY / std::max(1, get_row_step())) : -1;
            int rowOffset = (contentY >= 0) ? (contentY % std::max(1, get_row_step())) : 0;
            bool overRow = (idx >= 0 && idx < totalItems && rowOffset < get_row_height());
            SetCursor(LoadCursorW(nullptr, overRow ? IDC_HAND : IDC_ARROW));
        }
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
