#include "ui_main.h"
#include "app_icon.h"
#include "dialog_add_profile.h"
#include "dialog_benchmark.h"
#include "dialog_smartdns.h"
#include "dialog_ai_check.h"
#include "smartdns_verifier.h"
#include "app_updater.h"
#include "encoding_utils.h"
#include <dwmapi.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <sstream>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cwctype>
#include <string_view>
#include <objbase.h>
#include <propidl.h>
#include <gdiplus.h>
#include <initguid.h>
#include <uiautomation.h>

#ifdef _MSC_VER
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "oleaut32.lib")
#endif

using QuickDns::Encoding::utf8_to_wide;
using QuickDns::Encoding::wide_to_utf8;
using namespace quickdns;

#include "ui_palette.h"

namespace {
    constexpr const wchar_t* WINDOW_CLASS_NAME = L"QuickDNS_MainWindowClass";
    constexpr const wchar_t* GRAPH_CLASS_NAME  = L"QuickDNS_SparklineGraph";

    constexpr int WINDOW_CLIENT_WIDTH  = 580;
    constexpr int WINDOW_CLIENT_HEIGHT = 788;
    constexpr int MIN_CLIENT_WIDTH     = 520;
    constexpr int MIN_CLIENT_HEIGHT    = 560;

    void DrawChevronDown(Gdiplus::Graphics& g, float cx, float cy, float dpiScale, COLORREF col) {
        Gdiplus::Pen arrowPen(ToGdip(col), UiMetrics::ICON_STROKE * dpiScale);
        arrowPen.SetStartCap(Gdiplus::LineCapRound);
        arrowPen.SetEndCap(Gdiplus::LineCapRound);
        arrowPen.SetLineJoin(Gdiplus::LineJoinRound);

        float arm = 3.5f * dpiScale;
        float halfH = 1.75f * dpiScale;
        Gdiplus::PointF arrowPts[3] = {
            Gdiplus::PointF(cx - arm, cy - halfH),
            Gdiplus::PointF(cx,       cy + halfH),
            Gdiplus::PointF(cx + arm, cy - halfH)
        };
        g.DrawLines(&arrowPen, arrowPts, 3);
    }

    inline HMENU CtrlId(int id) {
        return reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id));
    }

    UINT query_system_or_monitor_dpi(HMONITOR hMon) {
        if (HMODULE hShcore = GetModuleHandleW(L"shcore.dll")) {
            using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            auto pfnMon = reinterpret_cast<GetDpiForMonitorFn>(
                reinterpret_cast<void*>(GetProcAddress(hShcore, "GetDpiForMonitor")));
            if (pfnMon && hMon) {
                UINT dpiX = 96;
                UINT dpiY = 96;
                if (SUCCEEDED(pfnMon(hMon, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)) && dpiX > 0) {
                    return dpiX;
                }
            }
        }
        if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
            using GetDpiForSystemFn = UINT(WINAPI*)();
            auto pfnSys = reinterpret_cast<GetDpiForSystemFn>(
                reinterpret_cast<void*>(GetProcAddress(hUser32, "GetDpiForSystem")));
            if (pfnSys) {
                UINT dpi = pfnSys();
                if (dpi > 0) {
                    return dpi;
                }
            }
        }
        HDC hdc = GetDC(nullptr);
        UINT dpi = 96;
        if (hdc) {
            int logPx = GetDeviceCaps(hdc, LOGPIXELSX);
            if (logPx > 0) {
                dpi = static_cast<UINT>(logPx);
            }
            ReleaseDC(nullptr, hdc);
        }
        return dpi;
    }

    void adjust_window_rect_for_dpi(RECT& rc, DWORD style, DWORD exStyle, UINT dpi) {
        if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
            using AdjustWindowRectExForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
            auto pfnAdjust = reinterpret_cast<AdjustWindowRectExForDpiFn>(
                reinterpret_cast<void*>(GetProcAddress(hUser32, "AdjustWindowRectExForDpi")));
            if (pfnAdjust && pfnAdjust(&rc, style, FALSE, exStyle, dpi)) {
                return;
            }
        }
        AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    }

    bool has_no_elevate_arg() {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv) {
            return false;
        }
        bool found = false;
        for (int i = 1; i < argc; ++i) {
            if (std::wstring_view(argv[i]) == L"--no-elevate") {
                found = true;
                break;
            }
        }
        LocalFree(argv);
        return found;
    }

    bool is_windows_build_below_22000() {
        static const bool is_below_22000 = []() -> bool {
            struct RtlOsVersionInfoExW {
                ULONG dwOSVersionInfoSize;
                ULONG dwMajorVersion;
                ULONG dwMinorVersion;
                ULONG dwBuildNumber;
                ULONG dwPlatformId;
                WCHAR szCSDVersion[128];
                USHORT wServicePackMajor;
                USHORT wServicePackMinor;
                USHORT wSuiteMask;
                UCHAR wProductType;
                UCHAR wReserved;
            };
            using PFN_RtlGetVersion = LONG(WINAPI*)(RtlOsVersionInfoExW*);
            HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
            if (hNtdll) {
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-function-type"
#endif
                auto pfn = reinterpret_cast<PFN_RtlGetVersion>(GetProcAddress(hNtdll, "RtlGetVersion"));
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
                if (pfn) {
                    RtlOsVersionInfoExW osvi{};
                    osvi.dwOSVersionInfoSize = sizeof(osvi);
                    if (pfn(&osvi) == 0) {
                        return osvi.dwBuildNumber < 22000;
                    }
                }
            }
            return false;
        }();
        return is_below_22000;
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
        case WM_MOUSEMOVE: {
            if (!anim->isTracking) {
                anim->isTracking = true;
                anim->targetHover = 1.0f;
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(TRACKMOUSEEVENT);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hWnd;
                TrackMouseEvent(&tme);
                SetTimer(hWnd, 2001, UiMetrics::ANIM_TICK_MS, nullptr);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            anim->isTracking = false;
            anim->targetHover = 0.0f;
            SetTimer(hWnd, 2001, UiMetrics::ANIM_TICK_MS, nullptr);
            break;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_LBUTTONDOWN: {
            anim->isPressed = true;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_LBUTTONUP: {
            anim->isPressed = false;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_TIMER: {
            if (wParam == 2001) {
                anim->hover = EaseOutStep(anim->hover, anim->targetHover);
                if (anim->hover == anim->targetHover) {
                    KillTimer(hWnd, 2001);
                }
                InvalidateRect(hWnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_NCDESTROY: {
            KillTimer(hWnd, 2001);
            RemovePropW(hWnd, L"QuickDnsAnim");
            delete anim;
            RemoveWindowSubclass(hWnd, AnimatedButtonSubclassProc, uIdSubclass);
            return 0;
        }
        }

        return DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    struct ComboAnimationState {
        MainWindow* pMain{nullptr};
        float hover{0.0f};
        float targetHover{0.0f};
        bool isTracking{false};
    };

    LRESULT CALLBACK CustomComboSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
                                             UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
        auto* state = reinterpret_cast<ComboAnimationState*>(dwRefData);
        if (!state || !state->pMain) {
            return DefSubclassProc(hWnd, uMsg, wParam, lParam);
        }

        switch (uMsg) {
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT && IsWindowEnabled(hWnd)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }
        case WM_MOUSEMOVE: {
            if (!state->isTracking) {
                state->isTracking = true;
                state->targetHover = 1.0f;
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(TRACKMOUSEEVENT);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hWnd;
                TrackMouseEvent(&tme);
                SetTimer(hWnd, 2002, UiMetrics::ANIM_TICK_MS, nullptr);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            state->isTracking = false;
            state->targetHover = 0.0f;
            SetTimer(hWnd, 2002, UiMetrics::ANIM_TICK_MS, nullptr);
            break;
        }
        case WM_TIMER: {
            if (wParam == 2002) {
                state->hover = EaseOutStep(state->hover, state->targetHover);
                if (state->hover == state->targetHover) {
                    KillTimer(hWnd, 2002);
                }
                InvalidateRect(hWnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_ERASEBKGND: {
            return 1;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);

            RECT rc;
            GetClientRect(hWnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            if (w <= 0 || h <= 0) {
                EndPaint(hWnd, &ps);
                return 0;
            }

            HDC hdcMem = CreateCompatibleDC(hdc);
            HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

            bool isDark = state->pMain->is_dark_mode();
            UiStyle uiStyle = state->pMain->get_ui_style();
            bool isEnabled = IsWindowEnabled(hWnd) != FALSE;
            float dpiScale = static_cast<float>(state->pMain->get_dpi()) / 96.0f;
            auto pal = GetPalette(isDark, uiStyle);
            float hoverVal = isEnabled ? state->hover : 0.0f;

            {
                Gdiplus::Graphics g(hdcMem);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

                state->pMain->paint_child_canvas_backdrop(g, hWnd, pal);

                float rW = static_cast<float>(w) - 1.0f;
                float rH = static_cast<float>(h) - 1.0f;
                float radius = ControlRadius(uiStyle) * dpiScale;
                Gdiplus::RectF boxRect(0.5f, 0.5f, rW, rH);

                if (uiStyle == UiStyle::LiquidGlass) {
                    DrawControlSurface(g, boxRect, radius, pal, isDark, uiStyle,
                                       false, state->isTracking, false, !isEnabled, hoverVal, dpiScale);
                } else {
                    Gdiplus::GraphicsPath boxPath;
                    AddRoundedRect(boxPath, boxRect, radius);

                    COLORREF baseFill = isDark ? pal.surfaceRaised : pal.cardBg;
                    COLORREF hoverFill = isDark ? pal.surfaceHover : pal.surfaceRaised;
                    COLORREF fillCol = LerpColor(baseFill, hoverFill, hoverVal);
                    Gdiplus::SolidBrush bgBrush(ToGdip(fillCol));
                    g.FillPath(&bgBrush, &boxPath);

                    BYTE borderAlpha = static_cast<BYTE>(HAIRLINE_ALPHA + static_cast<int>(16.0f * hoverVal));
                    Gdiplus::Pen borderPen(HairlineGdipColor(pal, borderAlpha), UiMetrics::HAIRLINE_PX * dpiScale);
                    g.DrawPath(&borderPen, &boxPath);
                }

                if (isEnabled && GetFocus() == hWnd) {
                    DrawFocusRing(g, pal, boxRect, radius, dpiScale);
                }

                COLORREF chevronCol = isEnabled
                    ? LerpColor(pal.textSecondary, pal.textPrimary, hoverVal)
                    : pal.textDisabled;
                DrawChevronDown(g, static_cast<float>(w) - 16.0f * dpiScale, static_cast<float>(h) * 0.5f, dpiScale, chevronCol);
            }

            // Draw selected item text
            int curSel = static_cast<int>(SendMessageW(hWnd, CB_GETCURSEL, 0, 0));
            std::wstring itemText;
            if (curSel != CB_ERR) {
                int len = static_cast<int>(SendMessageW(hWnd, CB_GETLBTEXTLEN, static_cast<WPARAM>(curSel), 0));
                if (len > 0) {
                    itemText.resize(static_cast<size_t>(len));
                    SendMessageW(hWnd, CB_GETLBTEXT, static_cast<WPARAM>(curSel), reinterpret_cast<LPARAM>(itemText.data()));
                }
            }

            SetBkMode(hdcMem, TRANSPARENT);
            SetTextColor(hdcMem, isEnabled ? pal.textPrimary : pal.textDisabled);
            HFONT hFont = state->pMain->get_font_regular();
            HGDIOBJ oldFont = SelectObject(hdcMem, hFont);

            RECT rcText = rc;
            rcText.left += static_cast<int>(UiMetrics::SPACE_12 * dpiScale);
            rcText.right -= static_cast<int>(UiMetrics::SPACE_32 * dpiScale);
            DrawTextW(hdcMem, itemText.c_str(), -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            SelectObject(hdcMem, oldFont);

            BitBlt(hdc, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);

            SelectObject(hdcMem, oldBmp);
            DeleteObject(hbmMem);
            DeleteDC(hdcMem);

            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_NCDESTROY: {
            KillTimer(hWnd, 2002);
            RemovePropW(hWnd, L"QuickDnsComboState");
            delete state;
            RemoveWindowSubclass(hWnd, CustomComboSubclassProc, uIdSubclass);
            return 0;
        }
        }

        return DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }
}

struct MainWindow::ModalDepthGuard {
    MainWindow* self;
    explicit ModalDepthGuard(MainWindow* s) : self(s) {
        ++self->m_modalDepth;
    }
    ~ModalDepthGuard() {
        if (--self->m_modalDepth == 0 &&
            self->m_deferredUpdateInfo.has_value() &&
            !self->m_isDestroying.load(std::memory_order_acquire) &&
            self->m_hWnd && IsWindow(self->m_hWnd))
        {
            auto* pDeferred = new quickdns::ReleaseInfo(std::move(*self->m_deferredUpdateInfo));
            self->m_deferredUpdateInfo.reset();
            if (!PostMessageW(self->m_hWnd, WM_APP_UPDATE_RESULT, 0, reinterpret_cast<LPARAM>(pDeferred))) {
                delete pDeferred;
            }
        }
    }
};

MainWindow::MainWindow()
    : m_dnsManager(std::make_unique<DnsManager>())
    , m_configManager(std::make_unique<ConfigManager>())
{
    m_isDarkMode = (m_configManager->get_theme_mode() != "light");
    m_uiStyle = ParseUiStyle(m_configManager->get_ui_style());
    auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    m_hbrBg = CreateSolidBrush(pal.bg);
    m_hbrCard = CreateSolidBrush(pal.cardBg);
}

MainWindow::~MainWindow() {
    m_isDestroying.store(true, std::memory_order_release);
    stop_ping_worker();
    m_tasks.join_all();
    remove_tray_icon();

    if (m_hWnd && IsWindow(m_hWnd)) {
        drain_pending_app_messages(m_hWnd);
        SetClassLongPtrW(m_hWnd, GCLP_HBRBACKGROUND, 0);
    }
    if (m_hToolTip && IsWindow(m_hToolTip)) {
        DestroyWindow(m_hToolTip);
        m_hToolTip = nullptr;
    }
    if (m_hInstance) {
        UnregisterClassW(GRAPH_CLASS_NAME, m_hInstance);
        UnregisterClassW(WINDOW_CLASS_NAME, m_hInstance);
    }

    if (m_hFontRegular) DeleteObject(m_hFontRegular);
    if (m_hFontMedium) DeleteObject(m_hFontMedium);
    if (m_hFontHeader) DeleteObject(m_hFontHeader);
    if (m_hFontMonospace) DeleteObject(m_hFontMonospace);
    if (m_hFontMonoSmall) DeleteObject(m_hFontMonoSmall);
    if (m_hFontSmall) DeleteObject(m_hFontSmall);

    if (m_hbrBg) DeleteObject(m_hbrBg);
    if (m_hbrCard) DeleteObject(m_hbrCard);
}

HWND MainWindow::get_modal_parent() const {
    if (!m_hWnd || !IsWindow(m_hWnd)) {
        return nullptr;
    }
    HWND hPopup = GetLastActivePopup(m_hWnd);
    return (hPopup && IsWindow(hPopup)) ? hPopup : m_hWnd;
}

void MainWindow::drain_pending_app_messages(HWND hWnd) {
    if (!hWnd) {
        return;
    }
    MSG msg{};
    while (PeekMessageW(&msg, hWnd, WM_APP, WM_APP + 16, PM_REMOVE | PM_NOYIELD)) {
        switch (msg.message) {
        case WM_APP_UPDATE_RESULT:
            delete reinterpret_cast<quickdns::ReleaseInfo*>(msg.lParam);
            break;
        case WM_APP_DOWNLOAD_RESULT:
            delete reinterpret_cast<quickdns::DownloadUpdateResult*>(msg.lParam);
            break;
        case WM_APP_SMARTDNS_RESULT:
            delete reinterpret_cast<quickdns::SmartDnsTrayResult*>(msg.lParam);
            break;
        case WM_APP_DNS_APPLIED:
            delete reinterpret_cast<quickdns::DnsApplyResult*>(msg.lParam);
            break;
        default:
            break;
        }
    }
}

UINT MainWindow::query_window_dpi(HWND hWnd) const {
    if (hWnd) {
        if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
            using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
            auto pfnWin = reinterpret_cast<GetDpiForWindowFn>(
                reinterpret_cast<void*>(GetProcAddress(hUser32, "GetDpiForWindow")));
            if (pfnWin) {
                UINT dpi = pfnWin(hWnd);
                if (dpi > 0) {
                    return dpi;
                }
            }
        }
    }
    HMONITOR hMon = hWnd ? MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST) : nullptr;
    return query_system_or_monitor_dpi(hMon);
}

int MainWindow::dpi_scale(int px) const {
    return MulDiv(px, static_cast<int>(m_dpi), 96);
}

float MainWindow::dpi_scale_f(float px) const {
    return px * (static_cast<float>(m_dpi) / 96.0f);
}

bool MainWindow::initialize(HINSTANCE hInstance, int nCmdShow) {
    m_hInstance = hInstance;
    register_window_class();

    POINT cursorPt{};
    if (!GetCursorPos(&cursorPt)) {
        cursorPt = { 0, 0 };
    }
    HMONITOR hMon = MonitorFromPoint(cursorPt, MONITOR_DEFAULTTONEAREST);
    m_dpi = query_system_or_monitor_dpi(hMon);

    DWORD dwStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME;
    RECT wr = { 0, 0, dpi_scale(WINDOW_CLIENT_WIDTH), dpi_scale(WINDOW_CLIENT_HEIGHT) };
    adjust_window_rect_for_dpi(wr, dwStyle, 0, m_dpi);
    int winWidth = wr.right - wr.left;
    int winHeight = wr.bottom - wr.top;

    // Center window inside target monitor work area and clamp to work area bounds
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
    int posX = rcWork.left + ((rcWork.right - rcWork.left) - winWidth) / 2;
    int posY = rcWork.top + ((rcWork.bottom - rcWork.top) - winHeight) / 2;
    clamp_window_to_workarea(posX, posY, winWidth, winHeight, hMon);

    std::wstring winTitle = L"QuickDNS";
    m_hWnd = CreateWindowExW(
        0,
        WINDOW_CLASS_NAME,
        winTitle.c_str(),
        dwStyle,
        posX, posY,
        winWidth, winHeight,
        nullptr,
        nullptr,
        m_hInstance,
        this
    );

    if (!m_hWnd) {
        return false;
    }

    m_dpi = query_window_dpi(m_hWnd);

    apply_modern_theme();
    setup_fonts();
    create_controls();
    reposition_controls();
    refresh_icons();
    setup_tray_icon();

    // Enable inter-process single-instance communication
    m_msgRestoreInstance = RegisterWindowMessageW(L"QuickDNS_RestoreExistingInstanceMessage");
    if (m_msgRestoreInstance != 0) {
        ChangeWindowMessageFilterEx(m_hWnd, m_msgRestoreInstance, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilter(m_msgRestoreInstance, MSGFLT_ADD);
    }

    // Load initial network & profile data
    refresh_network_adapters();
    populate_profiles_combobox();
    update_ping_target_ip();
    auto_sync_profile_with_adapter();
    update_status_card();

    // Start background ping worker (optimal interval: 3.0s = 60s history window)
    start_ping_worker();

    if (nCmdShow != SW_HIDE) {
        ShowWindow(m_hWnd, nCmdShow);
        UpdateWindow(m_hWnd);
    } else {
        m_inTray = true;
    }

    return true;
}

int MainWindow::run_message_loop() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB &&
            (msg.hwnd == m_hWnd || IsChild(m_hWnd, msg.hwnd)) && IsDialogMessageW(m_hWnd, &msg)) {
            HWND focus = GetFocus();
            if (m_scrollMax && IsChild(m_hWnd, focus)) {
                RECT item{}, client{};
                GetWindowRect(focus, &item);
                MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<POINT*>(&item), 2);
                GetClientRect(m_hWnd, &client);
                const int pad = dpi_scale(8);
                if (item.top < pad) scroll_to(m_scrollY + item.top - pad);
                else if (item.bottom + pad > client.bottom)
                    scroll_to(m_scrollY + item.bottom + pad - client.bottom);
            }
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void MainWindow::register_window_class() {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::window_proc_thunk;
    wc.hInstance = m_hInstance;
    wc.hIcon = LoadIconW(m_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = m_hbrBg;
    wc.lpszClassName = WINDOW_CLASS_NAME;
    wc.hIconSm = LoadIconW(m_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!wc.hIconSm) wc.hIconSm = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    // Register Custom Sparkline Graph Window Class
    WNDCLASSEXW gwc = {};
    gwc.cbSize = sizeof(WNDCLASSEXW);
    gwc.style = CS_HREDRAW | CS_VREDRAW;
    gwc.lpfnWndProc = &MainWindow::graph_proc_thunk;
    gwc.hInstance = m_hInstance;
    gwc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    gwc.hbrBackground = nullptr;
    gwc.lpszClassName = GRAPH_CLASS_NAME;
    RegisterClassExW(&gwc);
}

LRESULT CALLBACK MainWindow::window_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (uMsg == WM_NCCREATE) {
        auto* pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
        pThis = reinterpret_cast<MainWindow*>(pCreate->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    } else {
        pThis = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->handle_message(hWnd, uMsg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK MainWindow::graph_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (uMsg == WM_NCCREATE) {
        auto* pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
        pThis = reinterpret_cast<MainWindow*>(pCreate->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    } else {
        pThis = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->handle_graph_message(hWnd, uMsg, wParam, lParam);
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT MainWindow::handle_graph_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        draw_sparkline(hWnd, hdc);
        EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_LBUTTONUP: {
        // Clicking on the sparkline triggers an instant ping test
        trigger_immediate_ping();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1; // Handled with flicker-free double buffering
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT MainWindow::handle_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg != 0 && uMsg == m_msgRestoreInstance) {
        restore_from_tray();
        return 0;
    }

    switch (uMsg) {
    case WM_GETMINMAXINFO: {
        auto* pMMI = reinterpret_cast<MINMAXINFO*>(lParam);
        UINT dpi = query_window_dpi(hWnd);
        RECT rcMin = { 0, 0, MulDiv(MIN_CLIENT_WIDTH, static_cast<int>(dpi), 96), MulDiv(MIN_CLIENT_HEIGHT, static_cast<int>(dpi), 96) };
        adjust_window_rect_for_dpi(rcMin, static_cast<DWORD>(GetWindowLongW(hWnd, GWL_STYLE)),
                                   static_cast<DWORD>(GetWindowLongW(hWnd, GWL_EXSTYLE)), dpi);
        int minW = rcMin.right - rcMin.left;
        int minH = rcMin.bottom - rcMin.top;

        HMONITOR hMon = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);
        if (hMon) {
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hMon, &mi)) {
                int workW = mi.rcWork.right - mi.rcWork.left;
                int workH = mi.rcWork.bottom - mi.rcWork.top;
                if (workW > 0 && minW > workW) minW = workW;
                if (workH > 0 && minH > workH) minH = workH;
            }
        }

        pMMI->ptMinTrackSize.x = minW;
        pMMI->ptMinTrackSize.y = minH;
        return 0;
    }

    case WM_DPICHANGED: {
        UINT newDpi = HIWORD(wParam);
        if (newDpi > 0 && newDpi != m_dpi) {
            m_dpi = newDpi;
            quickdns::set_window_icons(m_hWnd, m_hInstance, dark_icon(), m_dpi);
            setup_fonts();
        }
        const auto* pSuggested = reinterpret_cast<const RECT*>(lParam);
        if (pSuggested) {
            int x = pSuggested->left;
            int y = pSuggested->top;
            int w = pSuggested->right - pSuggested->left;
            int h = pSuggested->bottom - pSuggested->top;
            HMONITOR hMon = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);
            clamp_window_to_workarea(x, y, w, h, hMon);
            SetWindowPos(hWnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        reposition_controls();
        return 0;
    }

    case WM_VSCROLL: {
        if (lParam || !m_scrollMax) break;
        RECT client{};
        GetClientRect(hWnd, &client);
        const int line = dpi_scale(UiMetrics::ROW_DEFAULT);
        switch (LOWORD(wParam)) {
        case SB_LINEUP: scroll_to(m_scrollY - line); break;
        case SB_LINEDOWN: scroll_to(m_scrollY + line); break;
        case SB_PAGEUP: scroll_to(m_scrollY - client.bottom); break;
        case SB_PAGEDOWN: scroll_to(m_scrollY + client.bottom); break;
        case SB_TOP: scroll_to(0); break;
        case SB_BOTTOM: scroll_to(m_scrollMax); break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: scroll_to(HIWORD(wParam)); break;
        }
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (!m_scrollMax) break;
        scroll_to(m_scrollY - GET_WHEEL_DELTA_WPARAM(wParam) * dpi_scale(72) / WHEEL_DELTA);
        return 0;

    case WM_SIZE: {
        if (wParam != SIZE_MINIMIZED) {
            reposition_controls();
        }
        return 0;
    }

    case WM_APP_RESTORE_INSTANCE: {
        restore_from_tray();
        return 0;
    }

    case WM_APP_UPDATE_RESULT: {
        m_isCheckingUpdate = false;
        if (m_hBtnCheckUpdate) {
            EnableWindow(m_hBtnCheckUpdate, TRUE);
            SetWindowTextW(m_hBtnCheckUpdate, L"Обновления");
        }

        std::unique_ptr<quickdns::ReleaseInfo> pInfo(reinterpret_cast<quickdns::ReleaseInfo*>(lParam));
        if (!pInfo) {
            MessageBoxW(get_modal_parent(),
                        L"Не удалось связаться с сервером GitHub Releases. Проверьте интернет-соединение.",
                        L"Ошибка обновления", MB_OK | MB_ICONWARNING);
            return 0;
        }

        quickdns::ReleaseInfo info = *pInfo;

        if (!info.is_newer) {
            std::wstring msg = L"У вас установлена последняя версия QuickDNS (v" + std::wstring(quickdns::APP_VERSION_W) + L").\nОбновлений не требуется.";
            MessageBoxW(get_modal_parent(), msg.c_str(), L"QuickDNS актуален", MB_OK | MB_ICONINFORMATION);
            return 0;
        }

        if (m_modalDepth > 0) {
            m_deferredUpdateInfo = std::move(info);
            return 0;
        }

        prompt_and_install_update(info);
        return 0;
    }

    case WM_APP_DOWNLOAD_RESULT: {
        m_isDownloadingUpdate = false;
        std::unique_ptr<quickdns::DownloadUpdateResult> res(reinterpret_cast<quickdns::DownloadUpdateResult*>(lParam));
        if (res && res->success) {
            m_forceExit = true;
            DestroyWindow(m_hWnd);
            return 0;
        }
        if (m_hBtnCheckUpdate) {
            EnableWindow(m_hBtnCheckUpdate, TRUE);
            SetWindowTextW(m_hBtnCheckUpdate, L"Обновления");
        }
        if (res && !res->success && !res->errorMessage.empty()) {
            MessageBoxW(get_modal_parent(), res->errorMessage.c_str(),
                        res->errorTitle.empty() ? L"Ошибка" : res->errorTitle.c_str(),
                        MB_OK | MB_ICONERROR);
        }
        return 0;
    }

    case WM_APP_EXIT_FOR_UPDATE: {
        m_isDownloadingUpdate = false;
        m_forceExit = true;
        DestroyWindow(m_hWnd);
        return 0;
    }

    case WM_COMMAND: {
        int wmId = LOWORD(wParam);
        int wmEvent = HIWORD(wParam);

        if (wmId == IDC_COMBO_ADAPTER && wmEvent == CBN_SELCHANGE) {
            on_adapter_changed();
            return 0;
        }
        if (wmId == IDC_COMBO_PROFILE && wmEvent == CBN_SELCHANGE) {
            on_profile_selected();
            return 0;
        }
        if ((wmId == IDC_EDIT_PROFILE_IP || wmId == IDC_EDIT_PROFILE_DOH) &&
            (wmEvent == EN_SETFOCUS || wmEvent == EN_KILLFOCUS)) {
            const RECT& rcField = (wmId == IDC_EDIT_PROFILE_IP) ? m_rcIpField : m_rcDohField;
            if (rcField.right > rcField.left && rcField.bottom > rcField.top) {
                InvalidateRect(hWnd, &rcField, FALSE);
            }
            return 0;
        }
        if (wmId == IDC_BTN_APPLY) {
            apply_selected_dns();
            return 0;
        }
        if (wmId == IDC_BTN_CHECK_UPDATE || wmId == IDM_TRAY_CHECK_UPDATE) {
            if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load()) {
                return 0;
            }
            check_manual_update();
            return 0;
        }
        if (wmId == IDC_BTN_BENCHMARK) {
            open_benchmark_dialog();
            return 0;
        }
        if (wmId == IDC_BTN_SMARTDNS_CATALOG) {
            open_smartdns_catalog_dialog();
            return 0;
        }
        if (wmId == IDC_BTN_AI_CHECK) {
            open_ai_check_dialog();
            return 0;
        }
        if (wmId == IDC_BTN_RESET_DHCP) {
            reset_to_dhcp();
            return 0;
        }
        if (wmId == IDC_BTN_FLUSH_DNS) {
            flush_dns_cache();
            return 0;
        }
        if (wmId == IDC_BTN_ADD_PROFILE) {
            open_add_profile_dialog();
            return 0;
        }
        if (wmId == IDC_BTN_DELETE_PROFILE) {
            if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load()) {
                return 0;
            }
            if (m_selectedProfileIndex >= 0 && m_selectedProfileIndex < static_cast<int>(m_profiles.size())) {
                const DnsProfile p = m_profiles[m_selectedProfileIndex];
                if (p.is_builtin) {
                    MessageBoxW(get_modal_parent(), L"Встроенные профили нельзя удалить.", L"Информация", MB_OK | MB_ICONINFORMATION);
                    return 0;
                }
                std::wstring pName = utf8_to_wide(p.name);
                std::wstring confirmMsg = L"Вы уверены, что хотите удалить профиль \"" + pName + L"\"?";
                if (MessageBoxW(get_modal_parent(), confirmMsg.c_str(), L"Подтверждение удаления", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    const bool wasActive = (m_configManager->get_active_profile_id() == p.id);
                    m_configManager->delete_profile(p.id);
                    if (wasActive) {
                        m_configManager->set_active_profile_id("dhcp");
                    }
                    m_configManager->save_to_file();
                    populate_profiles_combobox();
                    update_status_card();
                    show_tray_notification(L"Профиль удален", L"Профиль '" + pName + L"' успешно удален.");
                }
            }
            return 0;
        }
        if (wmId == IDC_BTN_IP_POOL) {
            show_ip_pool_picker();
            return 0;
        }
        if (wmId == IDC_BTN_COPY_IP) {
            wchar_t buf[256] = {0};
            if (m_hEditProfileIp) {
                GetWindowTextW(m_hEditProfileIp, buf, 256);
                copy_text_to_clipboard(buf);
            }
            return 0;
        }
        if (wmId == IDC_BTN_COPY_DOH) {
            wchar_t buf[512] = {0};
            if (m_hEditProfileDoh) {
                GetWindowTextW(m_hEditProfileDoh, buf, 512);
                copy_text_to_clipboard(buf);
            }
            return 0;
        }
        if (wmId == IDC_BTN_WIN_NETWORK) {
            open_windows_network_settings();
            return 0;
        }
        if (wmId == IDC_BTN_ICON_TOGGLE || wmId == IDM_TRAY_ICON_DARK || wmId == IDM_TRAY_ICON_LIGHT) {
            const bool dark = wmId == IDC_BTN_ICON_TOGGLE ? !dark_icon() : wmId == IDM_TRAY_ICON_DARK;
            m_configManager->set_icon_mode(dark ? "dark" : "light");
            refresh_icons();
            if (!m_configManager->save_to_file())
                MessageBoxW(get_modal_parent(), L"Не удалось сохранить выбор значка.", L"QuickDNS", MB_ICONWARNING);
            return 0;
        }
        if (wmId == IDC_BTN_NOTIFICATIONS || wmId == IDM_TRAY_NOTIFICATIONS) {
            toggle_notifications();
            return 0;
        }
        if (wmId == IDC_BTN_THEME_TOGGLE) {
            toggle_theme();
            return 0;
        }
        if (wmId == IDC_BTN_STYLE_TOGGLE) {
            toggle_ui_style();
            return 0;
        }
        if (wmId == IDM_TRAY_SHOW) {
            restore_from_tray();
            return 0;
        }
        if (wmId == IDM_TRAY_RESET_DHCP) {
            if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load()) {
                return 0;
            }
            reset_to_dhcp();
            return 0;
        }
        if (wmId == IDM_TRAY_FLUSH_DNS) {
            if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load()) {
                return 0;
            }
            flush_dns_cache();
            return 0;
        }
        if (wmId == IDM_TRAY_VERIFY_SMARTDNS) {
            if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load()) {
                return 0;
            }
            if (m_isVerifyingSmartDns.exchange(true)) {
                break;
            }
            auto profiles = m_configManager->get_all_profiles();
            if (profiles.empty()) {
                m_isVerifyingSmartDns = false;
                break;
            }
            HWND targetWnd = m_hWnd;
            m_tasks.run([this, targetWnd, profiles]() {
                auto results = quickdns::SmartDnsVerifier::verify_profiles(profiles, nullptr, &m_isDestroying);
                if (m_isDestroying.load(std::memory_order_acquire)) {
                    return;
                }
                int found_new = 0;
                for (const auto& r : results) {
                    if (r.ip_updated && !r.best_primary_ip.empty()) {
                        found_new++;
                    }
                }
                auto* pRes = new quickdns::SmartDnsTrayResult();
                pRes->found_new = found_new;
                if (m_isDestroying.load(std::memory_order_acquire) ||
                    !PostMessageW(targetWnd, WM_APP_SMARTDNS_RESULT, 0, reinterpret_cast<LPARAM>(pRes))) {
                    delete pRes;
                }
            });
            show_tray_notification(L"QuickDNS", L"Запущена проверка серверов SmartDNS...");
            return 0;
        }
        if (wmId == IDM_TRAY_EXIT) {
            if (m_modalDepth > 0) {
                restore_from_tray();
                MessageBoxW(get_modal_parent(),
                            L"Закройте открытое диалоговое окно перед выходом из QuickDNS.",
                            L"QuickDNS", MB_OK | MB_ICONWARNING);
                return 0;
            }
            if (m_isBusy.load() || m_isDownloadingUpdate.load()) {
                MessageBoxW(get_modal_parent(),
                            m_isDownloadingUpdate.load()
                                ? L"Дождитесь завершения загрузки и установки обновления."
                                : L"Дождитесь завершения текущей сетевой операции.",
                            L"QuickDNS", MB_OK | MB_ICONWARNING);
                return 0;
            }
            DestroyWindow(m_hWnd);
            return 0;
        }
        if (wmId >= IDM_TRAY_PRESET_FIRST && wmId <= IDM_TRAY_PRESET_LAST) {
            if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load()) {
                return 0;
            }
            on_tray_preset_selected(wmId);
            return 0;
        }
        break;
    }

    case WM_APP_SMARTDNS_RESULT: {
        m_isVerifyingSmartDns = false;
        if (m_hBtnIpPool) {
            SetWindowTextW(m_hBtnIpPool, L"Пул IP");
            bool enablePool = (m_selectedProfileIndex >= 0 &&
                               m_selectedProfileIndex < static_cast<int>(m_profiles.size()) &&
                               !m_profiles[m_selectedProfileIndex].is_dhcp);
            EnableWindow(m_hBtnIpPool, enablePool);
        }
        std::unique_ptr<quickdns::SmartDnsTrayResult> res(reinterpret_cast<quickdns::SmartDnsTrayResult*>(lParam));
        if (res) {
            if (res->is_single_pool_ping) {
                if (!res->best_primary_ip.empty() && res->best_primary_latency >= 0) {
                    auto optProf = m_configManager->get_profile_by_id(res->profile_id);
                    if (optProf) {
                        DnsProfile prof = *optProf;
                        prof.primary_ipv4 = res->best_primary_ip;
                        if (!res->best_secondary_ip.empty()) {
                            prof.secondary_ipv4 = res->best_secondary_ip;
                        }
                        for (const auto& ip : res->alive_ips) {
                            if (!ip.empty() && std::find(prof.ip_pool.begin(), prof.ip_pool.end(), ip) == prof.ip_pool.end()) {
                                prof.ip_pool.push_back(ip);
                            }
                        }
                        m_configManager->update_profile(prof);
                        m_configManager->save_to_file();
                    }
                    m_profiles = m_configManager->get_all_profiles();
                    on_profile_selected();
                    update_status_card();
                    std::wstring msg = L"Автоподбор пула (" + res->profile_name + L"): " +
                                       utf8_to_wide(res->best_primary_ip) +
                                       (res->best_secondary_ip.empty() ? L"" : (L", " + utf8_to_wide(res->best_secondary_ip))) +
                                       L" \u2022 Задержка: " + std::to_wstring(res->best_primary_latency) + L" мс";
                    show_tray_notification(L"Пул IP обновлен", msg);
                } else {
                    show_tray_notification(L"Автоподбор пула IP", L"Не удалось получить отклик от IP-адресов пула.");
                }
                return 0;
            }
            if (res->found_new > 0) {
                std::wstring msg = L"Найдены новые IP для " + std::to_wstring(res->found_new) + L" профилей, откройте окно SmartDNS для подтверждения";
                show_tray_notification(L"QuickDNS SmartDNS", msg.c_str());
            } else {
                show_tray_notification(L"QuickDNS SmartDNS", L"Проверка завершена. Все IP-адреса SmartDNS актуальны.");
            }
        }
        if (!m_isDestroying.load(std::memory_order_acquire) && m_hWnd && IsWindow(m_hWnd)) {
            PostMessageW(m_hWnd, WM_APP_REFRESH_STATUS, 0, 0);
        }
        return 0;
    }

    case WM_APP_TRAYMSG: {
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
            restore_from_tray();
        } else if (lParam == WM_RBUTTONUP) {
            show_tray_context_menu();
        }
        return 0;
    }

    case WM_APP_DNS_APPLIED: {
        std::unique_ptr<quickdns::DnsApplyResult> res(reinterpret_cast<quickdns::DnsApplyResult*>(lParam));
        m_isBusy = false;
        EnableWindow(m_hBtnApply, TRUE);
        EnableWindow(m_hBtnBenchmark, TRUE);
        if (m_hBtnSmartDnsCatalog) EnableWindow(m_hBtnSmartDnsCatalog, TRUE);
        if (m_hBtnAiCheck) EnableWindow(m_hBtnAiCheck, TRUE);
        EnableWindow(m_hBtnResetDhcp, TRUE);
        EnableWindow(m_hBtnFlushDns, TRUE);
        if (m_hBtnWinNetwork) EnableWindow(m_hBtnWinNetwork, TRUE);

        if (res) {
            if (res->success) {
                m_configManager->set_active_profile_id(res->profile_id);
                m_configManager->save_to_file();
                if (res->is_dhcp) {
                    show_tray_notification(L"Сброс DNS", L"Адаптер переключен на автоматический DNS (DHCP).");
                } else {
                    show_tray_notification(L"DNS обновлен", L"Профиль '" + res->profile_name + L"' успешно применен.");
                }
                if (res->ipv6_warning) {
                    MessageBoxW(get_modal_parent(),
                                L"У профиля нет IPv6 DNS, запросы могут идти через DNS роутера.",
                                L"Предупреждение QuickDNS", MB_OK | MB_ICONWARNING);
                }
            } else {
                MessageBoxW(get_modal_parent(), res->message.c_str(), L"Ошибка", MB_OK | MB_ICONERROR);
            }
        }

        refresh_network_adapters();
        update_status_card();
        trigger_immediate_ping();
        return 0;
    }

    case WM_APP_REFRESH_STATUS: {
        m_profiles = m_configManager->get_all_profiles();
        populate_profiles_combobox();
        refresh_network_adapters();
        update_status_card();
        trigger_immediate_ping();
        if (lParam > 0) {
            std::wstring msg = L"Обновлены IP-адреса для " + std::to_wstring(lParam) + L" провайдеров SmartDNS.";
            show_tray_notification(L"QuickDNS", msg);
        }
        return 0;
    }

    case WM_APP_PING_UPDATED: {
        invalidate_status_node();
        if (m_hGraphWnd && IsWindow(m_hGraphWnd)) {
            InvalidateRect(m_hGraphWnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_MEASUREITEM: {
        auto* pMis = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if (pMis && pMis->CtlType == ODT_COMBOBOX) {
            pMis->itemHeight = static_cast<UINT>(dpi_scale(UiMetrics::ROW_COMPACT));
            return TRUE;
        }
        break;
    }

    case WM_DRAWITEM: {
        auto* pDis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if (pDis) {
            if (pDis->CtlType == ODT_BUTTON) {
                if (pDis->CtlID == IDC_BTN_THEME_TOGGLE || pDis->CtlID == IDC_BTN_NOTIFICATIONS ||
                    pDis->CtlID == IDC_BTN_ICON_TOGGLE) {
                    draw_header_icon_button(pDis);
                } else if (pDis->CtlID == IDC_BTN_STYLE_TOGGLE) {
                    draw_style_toggle_button(pDis);
                } else {
                    draw_custom_button(pDis);
                }
                return TRUE;
            } else if (pDis->CtlType == ODT_COMBOBOX) {
                draw_combobox_item(pDis);
                return TRUE;
            }
        }
        break;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_CTLCOLORLISTBOX: {
        HDC hdcList = reinterpret_cast<HDC>(wParam);
        auto pal = GetPalette(m_isDarkMode, m_uiStyle);
        SetBkMode(hdcList, OPAQUE);
        SetTextColor(hdcList, pal.textPrimary);
        SetBkColor(hdcList, pal.cardBg);
        return reinterpret_cast<INT_PTR>(m_hbrCard);
    }

    case WM_CTLCOLORSTATIC: {
        HDC hdcStatic = reinterpret_cast<HDC>(wParam);
        HWND hwndStatic = reinterpret_cast<HWND>(lParam);
        auto pal = GetPalette(m_isDarkMode, m_uiStyle);

        if (hwndStatic == m_hEditProfileIp || hwndStatic == m_hEditProfileDoh) {
            SetBkMode(hdcStatic, OPAQUE);
            SetTextColor(hdcStatic, pal.textPrimary);
            SetBkColor(hdcStatic, pal.cardBg);
            return reinterpret_cast<INT_PTR>(m_hbrCard);
        }

        if (hwndStatic == m_hFooterVersion) {
            SetTextColor(hdcStatic, pal.textMuted);
        } else if (hwndStatic == m_hTitleLabel || hwndStatic == m_hStatusAdapterName || hwndStatic == m_hStatusDnsList) {
            SetTextColor(hdcStatic, pal.textPrimary);
        } else {
            SetTextColor(hdcStatic, pal.textSecondary);
        }

        if (m_uiStyle == UiStyle::LiquidGlass) {
            SetBkMode(hdcStatic, TRANSPARENT);
            return reinterpret_cast<INT_PTR>(GetStockObject(NULL_BRUSH));
        }

        const bool inStatusCard = (hwndStatic == m_hStatusAdapterName ||
                                   hwndStatic == m_hStatusDnsList ||
                                   hwndStatic == m_hStatusBadge ||
                                   hwndStatic == m_hStatusMatch);

        SetBkMode(hdcStatic, OPAQUE);
        SetBkColor(hdcStatic, inStatusCard ? pal.cardBg : pal.bg);
        return reinterpret_cast<INT_PTR>(inStatusCard ? m_hbrCard : m_hbrBg);
    }

    case WM_CTLCOLOREDIT: {
        HDC hdcEdit = reinterpret_cast<HDC>(wParam);
        auto pal = GetPalette(m_isDarkMode, m_uiStyle);
        SetBkMode(hdcEdit, OPAQUE);
        SetTextColor(hdcEdit, pal.textPrimary);
        SetBkColor(hdcEdit, pal.cardBg);
        return reinterpret_cast<INT_PTR>(m_hbrCard);
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rcClient{};
        GetClientRect(hWnd, &rcClient);
        const int paintW = ps.rcPaint.right - ps.rcPaint.left;
        const int paintH = ps.rcPaint.bottom - ps.rcPaint.top;
        if (paintW <= 0 || paintH <= 0) {
            EndPaint(hWnd, &ps);
            return 0;
        }

        auto pal = GetPalette(m_isDarkMode, m_uiStyle);
        const float dpiScale = static_cast<float>(m_dpi) / 96.0f;

        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hbmMem = CreateCompatibleBitmap(hdc, paintW, paintH);
        HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

        {
            Gdiplus::Graphics g(hdcMem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            g.TranslateTransform(-static_cast<float>(ps.rcPaint.left), -static_cast<float>(ps.rcPaint.top));

            // 0. Window Canvas (flat graphite or subtle LiquidGlass ambient canvas)
            PaintWindowCanvas(g, rcClient, pal, m_isDarkMode, m_uiStyle);

            const float cardW = static_cast<float>(m_rcStatusCard.right - m_rcStatusCard.left);
            const float cardH = static_cast<float>(m_rcStatusCard.bottom - m_rcStatusCard.top);

            if (cardW > 4.0f && cardH > 4.0f) {
                Gdiplus::SolidBrush cardBrush(ToGdip(pal.cardBg));
                Gdiplus::Pen hairlinePen(HairlineGdipColor(pal), UiMetrics::HAIRLINE_PX * dpiScale);

                // 1. Live Telemetry Status Card
                Gdiplus::RectF cardRect(
                    static_cast<float>(m_rcStatusCard.left) + 0.5f,
                    static_cast<float>(m_rcStatusCard.top) + 0.5f,
                    cardW - 1.0f,
                    cardH - 1.0f
                );
                DrawSurfaceCard(g, cardRect, CardRadius(m_uiStyle) * dpiScale,
                                pal, m_isDarkMode, m_uiStyle, false, dpiScale);

                // Signature 6px flat live resolver status node dot (no glow halo)
                if (m_rcStatusDot.right > m_rcStatusDot.left && m_rcStatusDot.bottom > m_rcStatusDot.top) {
                    float dotD = static_cast<float>(UiMetrics::STATUS_DOT) * dpiScale;
                    float cx = 0.5f * static_cast<float>(m_rcStatusDot.left + m_rcStatusDot.right);
                    float cy = 0.5f * static_cast<float>(m_rcStatusDot.top + m_rcStatusDot.bottom);
                    Gdiplus::SolidBrush dotBrush(ToGdip(get_status_node_color(pal)));
                    g.FillEllipse(&dotBrush, cx - dotD * 0.5f, cy - dotD * 0.5f, dotD, dotD);
                }

                // 2. Quiet 1px Hairline Separator
                if (m_sepY > 0) {
                    float sepY = static_cast<float>(m_sepY) + 0.5f;
                    Gdiplus::Pen sepPen(
                        (m_uiStyle == UiStyle::LiquidGlass) ? ToGdip(pal.separator) : HairlineGdipColor(pal),
                        UiMetrics::HAIRLINE_PX * dpiScale);
                    g.DrawLine(&sepPen,
                               static_cast<float>(m_rcStatusCard.left),
                               sepY,
                               static_cast<float>(m_rcStatusCard.right),
                               sepY);
                }

                // 3. Rounded Containers for Read-Only IP / DoH Fields
                struct FieldPaintInfo {
                    HWND hEdit;
                    RECT rcBox;
                };
                const FieldPaintInfo fields[2] = {
                    { m_hEditProfileIp,  m_rcIpField  },
                    { m_hEditProfileDoh, m_rcDohField }
                };
                HWND hFocused = GetFocus();
                const float ctrlRadius = ControlRadius(m_uiStyle) * dpiScale;
                for (const auto& f : fields) {
                    float fw = static_cast<float>(f.rcBox.right - f.rcBox.left) - 1.0f;
                    float fh = static_cast<float>(f.rcBox.bottom - f.rcBox.top) - 1.0f;
                    if (fw > 0.0f && fh > 0.0f) {
                        Gdiplus::RectF edRect(
                            static_cast<float>(f.rcBox.left) + 0.5f,
                            static_cast<float>(f.rcBox.top) + 0.5f,
                            fw, fh
                        );
                        Gdiplus::GraphicsPath edPath;
                        AddRoundedRect(edPath, edRect, ctrlRadius);

                        if (m_uiStyle == UiStyle::LiquidGlass) {
                            if (!m_isDarkMode) {
                                Gdiplus::RectF shRect(edRect.X, edRect.Y + 1.0f * dpiScale, edRect.Width, edRect.Height);
                                Gdiplus::GraphicsPath shPath;
                                AddRoundedRect(shPath, shRect, ctrlRadius);
                                Gdiplus::SolidBrush shBrush(ToGdip(pal.textPrimary, 12));
                                g.FillPath(&shBrush, &shPath);
                            }

                            // Core fill matches pal.cardBg exactly so the child Win32 EDIT has zero seams
                            g.FillPath(&cardBrush, &edPath);

                            // Curved top specular rim strictly above the EDIT's 7px top inset
                            {
                                Gdiplus::GraphicsState st = g.Save();
                                g.SetClip(&edPath, Gdiplus::CombineModeIntersect);
                                const float rimH = 6.0f * dpiScale;
                                g.SetClip(Gdiplus::RectF(edRect.X, edRect.Y, edRect.Width, rimH), Gdiplus::CombineModeIntersect);
                                const float inset = 0.75f * dpiScale;
                                Gdiplus::RectF innerRect(edRect.X + inset, edRect.Y + inset,
                                                         edRect.Width - 2.0f * inset, edRect.Height - 2.0f * inset);
                                if (innerRect.Width > 2.0f && innerRect.Height > 2.0f) {
                                    Gdiplus::GraphicsPath innerPath;
                                    AddRoundedRect(innerPath, innerRect, (std::max)(2.0f, ctrlRadius - inset));
                                    Gdiplus::LinearGradientBrush specBrush(
                                        Gdiplus::PointF(innerRect.X, innerRect.Y),
                                        Gdiplus::PointF(innerRect.X, innerRect.Y + rimH),
                                        ToGdip(pal.btnPrimaryText, m_isDarkMode ? 48 : 196),
                                        ToGdip(pal.btnPrimaryText, 0));
                                    specBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
                                    Gdiplus::Pen specPen(&specBrush, UiMetrics::HAIRLINE_PX * dpiScale);
                                    g.DrawPath(&specPen, &innerPath);
                                }
                                g.Restore(st);
                            }

                            Gdiplus::LinearGradientBrush rimBrush(
                                Gdiplus::PointF(edRect.X, edRect.Y),
                                Gdiplus::PointF(edRect.X, edRect.GetBottom()),
                                ToGdip(pal.btnPrimaryText, m_isDarkMode ? 52 : 210),
                                ToGdip(pal.cardBorder, m_isDarkMode ? 200 : 230));
                            rimBrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
                            Gdiplus::Pen rimPen(&rimBrush, UiMetrics::HAIRLINE_PX * dpiScale);
                            g.DrawPath(&rimPen, &edPath);
                        } else {
                            g.FillPath(&cardBrush, &edPath);
                            g.DrawPath(&hairlinePen, &edPath);
                        }

                        if (f.hEdit && hFocused == f.hEdit) {
                            DrawFocusRing(g, pal, edRect, ctrlRadius, dpiScale);
                        }
                    }
                }
            }
        }

        BitBlt(hdc, ps.rcPaint.left, ps.rcPaint.top, paintW, paintH, hdcMem, 0, 0, SRCCOPY);

        SelectObject(hdcMem, oldBmp);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);

        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_SYSCOMMAND: {
        if ((wParam & 0xFFF0) == SC_MINIMIZE) {
            ShowWindow(m_hWnd, SW_HIDE);
            m_inTray = true;
            show_tray_notification(L"QuickDNS свернут в трей", L"Приложение продолжает работать. Нажмите на значок для быстрого переключения DNS.");
            return 0;
        }
        break;
    }

    case WM_CLOSE: {
        if (!m_forceExit) {
            if (m_modalDepth > 0) {
                restore_from_tray();
                return 0;
            }
            if (m_isBusy.load() || m_isDownloadingUpdate.load()) {
                MessageBoxW(get_modal_parent(),
                            m_isDownloadingUpdate.load()
                                ? L"Дождитесь завершения загрузки и установки обновления."
                                : L"Дождитесь завершения текущей сетевой операции.",
                            L"QuickDNS", MB_OK | MB_ICONWARNING);
                return 0;
            }
        }
        DestroyWindow(m_hWnd);
        return 0;
    }

    case WM_DESTROY: {
        m_isDestroying.store(true, std::memory_order_release);
        stop_ping_worker();
        m_tasks.join_all();
        drain_pending_app_messages(hWnd);
        SetClassLongPtrW(hWnd, GCLP_HBRBACKGROUND, 0);
        remove_tray_icon();
        PostQuitMessage(0);
        return 0;
    }

    case WM_NCDESTROY: {
        if (hWnd == m_hWnd) {
            m_hWnd = nullptr;
        }
        break;
    }
    }

    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

void MainWindow::apply_modern_theme() {
    ApplyWindowStyleBackdrop(m_hWnd, m_isDarkMode, m_uiStyle);
}

COLORREF MainWindow::sample_canvas_color_for_child(HWND hChild, const quickdns::ColorPalette& pal) const {
    if (m_uiStyle != UiStyle::LiquidGlass || !m_hWnd || !hChild) {
        return pal.bg;
    }
    RECT rcClient{}, rcChild{};
    if (!GetClientRect(m_hWnd, &rcClient) || !GetWindowRect(hChild, &rcChild)) {
        return pal.bg;
    }
    MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<LPPOINT>(&rcChild), 2);
    const int clientH = rcClient.bottom - rcClient.top;
    if (clientH <= 0) {
        return pal.bg;
    }
    const float midY = 0.5f * static_cast<float>(rcChild.top + rcChild.bottom);
    const float normY = midY / static_cast<float>(clientH);
    return SampleCanvasColor(normY, pal, m_isDarkMode, m_uiStyle);
}

void MainWindow::paint_child_canvas_backdrop(Gdiplus::Graphics& g, HWND hChild, const quickdns::ColorPalette& pal) const {
    if (m_uiStyle != UiStyle::LiquidGlass || !m_hWnd || !hChild) {
        g.Clear(ToGdip(pal.bg));
        return;
    }
    RECT rcClient{}, rcChild{};
    if (GetClientRect(m_hWnd, &rcClient) && GetWindowRect(hChild, &rcChild) &&
        rcClient.right > rcClient.left && rcClient.bottom > rcClient.top) {
        MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<LPPOINT>(&rcChild), 2);
        Gdiplus::GraphicsState st = g.Save();
        g.TranslateTransform(-static_cast<float>(rcChild.left), -static_cast<float>(rcChild.top));
        PaintWindowCanvas(g, rcClient, pal, m_isDarkMode, m_uiStyle);
        g.Restore(st);
        return;
    }
    g.Clear(ToGdip(sample_canvas_color_for_child(hChild, pal)));
}

void MainWindow::set_static_text(HWND hCtrl, const wchar_t* text) {
    if (!hCtrl || !IsWindow(hCtrl)) return;
    if (m_uiStyle == UiStyle::LiquidGlass) {
        SendMessageW(hCtrl, WM_SETREDRAW, FALSE, 0);
        SetWindowTextW(hCtrl, text);
        SendMessageW(hCtrl, WM_SETREDRAW, TRUE, 0);
        if (m_hWnd && IsWindow(m_hWnd)) {
            RECT rc{};
            if (GetWindowRect(hCtrl, &rc)) {
                MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<LPPOINT>(&rc), 2);
                InvalidateRect(m_hWnd, &rc, FALSE);
            }
        }
        InvalidateRect(hCtrl, nullptr, FALSE);
    } else {
        SetWindowTextW(hCtrl, text);
        InvalidateRect(hCtrl, nullptr, TRUE);
    }
}

void MainWindow::refresh_appearance() {
    auto pal = GetPalette(m_isDarkMode, m_uiStyle);

    HBRUSH hNewBg = CreateSolidBrush(pal.bg);
    HBRUSH hOldBg = m_hbrBg;
    m_hbrBg = hNewBg;

    HBRUSH hNewCard = CreateSolidBrush(pal.cardBg);
    HBRUSH hOldCard = m_hbrCard;
    m_hbrCard = hNewCard;

    if (m_hWnd && IsWindow(m_hWnd)) {
        SetClassLongPtrW(m_hWnd, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(m_hbrBg));
    }

    if (hOldBg) DeleteObject(hOldBg);
    if (hOldCard) DeleteObject(hOldCard);

    ApplyWindowStyleBackdrop(m_hWnd, m_isDarkMode, m_uiStyle);

    // Update Tooltip text for theme toggle button
    if (m_hToolTip && m_hBtnThemeToggle) {
        TOOLINFOW ti{};
        ti.cbSize = sizeof(TOOLINFOW);
        ti.uFlags = TTF_IDISHWND;
        ti.hwnd = m_hWnd;
        ti.uId = reinterpret_cast<UINT_PTR>(m_hBtnThemeToggle);
        std::wstring tip = m_isDarkMode ? L"Переключить на светлую тему" : L"Переключить на темную тему";
        ti.lpszText = const_cast<LPWSTR>(tip.c_str());
        SendMessageW(m_hToolTip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
    }

    // Update label & tooltip text for UI style toggle button
    if (m_hBtnStyleToggle) {
        SetWindowTextW(m_hBtnStyleToggle, (m_uiStyle == UiStyle::LiquidGlass) ? L"Стекло" : L"Графит");
        if (m_hToolTip) {
            TOOLINFOW ti{};
            ti.cbSize = sizeof(TOOLINFOW);
            ti.uFlags = TTF_IDISHWND;
            ti.hwnd = m_hWnd;
            ti.uId = reinterpret_cast<UINT_PTR>(m_hBtnStyleToggle);
            std::wstring styleTip = (m_uiStyle == UiStyle::LiquidGlass)
                ? L"Стиль интерфейса: Стекло. Нажмите для переключения на Графит"
                : L"Стиль интерфейса: Графит. Нажмите для переключения на Стекло";
            ti.lpszText = const_cast<LPWSTR>(styleTip.c_str());
            SendMessageW(m_hToolTip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
        }
    }

    if (m_hComboAdapter) InvalidateRect(m_hComboAdapter, nullptr, TRUE);
    if (m_hComboProfile) InvalidateRect(m_hComboProfile, nullptr, TRUE);
    if (m_hGraphWnd) InvalidateRect(m_hGraphWnd, nullptr, TRUE);

    // Force full repaint of window and all child controls
    if (m_hWnd && IsWindow(m_hWnd)) {
        InvalidateRect(m_hWnd, nullptr, TRUE);
        RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

bool MainWindow::dark_icon() const {
    return m_configManager->get_icon_mode() == "dark";
}

void MainWindow::refresh_icons() {
    quickdns::set_window_icons(m_hWnd, m_hInstance, dark_icon(), m_dpi);
    if (m_trayIconAdded) {
        auto updated = m_nid;
        updated.uFlags = NIF_ICON;
        updated.hIcon = app_icon(m_hInstance, dark_icon(), m_dpi, 16);
        if (updated.hIcon && Shell_NotifyIconW(NIM_MODIFY, &updated))
            m_nid.hIcon = updated.hIcon;
    }
    update_header_button(m_hBtnIconToggle, dark_icon() ? L"Сменить значок на светлый" : L"Сменить значок на тёмный", false);
    sync_shortcut_icons(dark_icon());
}

void MainWindow::apply_theme(bool isDark) {
    m_isDarkMode = isDark;
    refresh_appearance();
}

void MainWindow::toggle_theme() {
    apply_theme(!m_isDarkMode);
    m_configManager->set_theme_mode(m_isDarkMode ? "dark" : "light");
    m_configManager->save_to_file();
}

void MainWindow::apply_ui_style(UiStyle style) {
    m_uiStyle = style;
    refresh_appearance();
}

void MainWindow::toggle_ui_style() {
    UiStyle nextStyle = (m_uiStyle == UiStyle::LiquidGlass) ? UiStyle::Graphite : UiStyle::LiquidGlass;
    apply_ui_style(nextStyle);
    m_configManager->set_ui_style(UiStyleToString(m_uiStyle));
    m_configManager->save_to_file();
}

void MainWindow::attach_button_effects(HWND hBtn, UINT_PTR subclassId) {
    if (!hBtn) return;
    auto* anim = new ButtonAnimationState();
    SetPropW(hBtn, L"QuickDnsAnim", reinterpret_cast<HANDLE>(anim));
    SetWindowSubclass(hBtn, AnimatedButtonSubclassProc, subclassId, reinterpret_cast<DWORD_PTR>(anim));
}

void MainWindow::attach_combobox_effects(HWND hCombo, UINT_PTR subclassId) {
    if (!hCombo) return;
    auto* state = new ComboAnimationState();
    state->pMain = this;
    SetPropW(hCombo, L"QuickDnsComboState", reinterpret_cast<HANDLE>(state));
    SetWindowSubclass(hCombo, CustomComboSubclassProc, subclassId, reinterpret_cast<DWORD_PTR>(state));
}

void MainWindow::setup_fonts() {
    HFONT oldRegular = m_hFontRegular;
    HFONT oldMedium = m_hFontMedium;
    HFONT oldHeader = m_hFontHeader;
    HFONT oldMonospace = m_hFontMonospace;
    HFONT oldMonoSmall = m_hFontMonoSmall;
    HFONT oldSmall = m_hFontSmall;

    m_hFontRegular   = quickdns::create_ui_hfont(dpi_scale(UiMetrics::FONT_BODY), FW_NORMAL);
    m_hFontMedium    = quickdns::create_ui_hfont(dpi_scale(UiMetrics::FONT_BODY), FW_MEDIUM);
    m_hFontHeader    = quickdns::create_ui_hfont(dpi_scale(16), FW_SEMIBOLD);
    m_hFontMonospace = quickdns::create_mono_hfont(dpi_scale(UiMetrics::FONT_MONO), FW_NORMAL);
    m_hFontMonoSmall = quickdns::create_mono_hfont(dpi_scale(UiMetrics::FONT_SMALL), FW_NORMAL);
    m_hFontSmall     = quickdns::create_ui_hfont(dpi_scale(UiMetrics::FONT_SMALL), FW_NORMAL);

    auto assignFont = [](HWND hCtrl, HFONT hFont) {
        if (hCtrl && hFont) {
            SendMessageW(hCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), TRUE);
        }
    };

    assignFont(m_hTitleLabel, m_hFontHeader);
    assignFont(m_hStatusAdapterName, m_hFontMedium);
    assignFont(m_hStatusDnsList, m_hFontMonospace);
    assignFont(m_hStatusBadge, m_hFontSmall);
    assignFont(m_hStatusMatch, m_hFontSmall);

    assignFont(m_hLblAdapter, m_hFontSmall);
    assignFont(m_hComboAdapter, m_hFontRegular);
    assignFont(m_hLblProfile, m_hFontSmall);
    assignFont(m_hComboProfile, m_hFontRegular);

    assignFont(m_hLblIp, m_hFontSmall);
    assignFont(m_hEditProfileIp, m_hFontMonospace);
    assignFont(m_hBtnIpPool, m_hFontSmall);
    assignFont(m_hBtnCopyIp, m_hFontSmall);
    assignFont(m_hLblDoh, m_hFontSmall);
    assignFont(m_hEditProfileDoh, m_hFontMonoSmall);
    assignFont(m_hBtnCopyDoh, m_hFontSmall);
    assignFont(m_hProfileDetails, m_hFontSmall);

    assignFont(m_hBtnCheckUpdate, m_hFontSmall);
    assignFont(m_hBtnStyleToggle, m_hFontSmall);
    assignFont(m_hBtnApply, m_hFontMedium);
    assignFont(m_hBtnBenchmark, m_hFontRegular);
    assignFont(m_hBtnSmartDnsCatalog, m_hFontRegular);
    assignFont(m_hBtnAiCheck, m_hFontRegular);
    assignFont(m_hBtnAddProfile, m_hFontRegular);
    assignFont(m_hBtnDeleteProfile, m_hFontRegular);
    assignFont(m_hBtnResetDhcp, m_hFontRegular);
    assignFont(m_hBtnFlushDns, m_hFontRegular);
    assignFont(m_hBtnWinNetwork, m_hFontRegular);
    assignFont(m_hFooterVersion, m_hFontSmall);

    if (oldRegular) DeleteObject(oldRegular);
    if (oldMedium) DeleteObject(oldMedium);
    if (oldHeader) DeleteObject(oldHeader);
    if (oldMonospace) DeleteObject(oldMonospace);
    if (oldMonoSmall) DeleteObject(oldMonoSmall);
    if (oldSmall) DeleteObject(oldSmall);
}

void MainWindow::create_controls() {
    // 1. Header Row (context title + compact utility controls)
    m_hTitleLabel = CreateWindowExW(0, L"STATIC", L"Подключение",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
        0, 0, 0, 0, m_hWnd, nullptr, m_hInstance, nullptr);

    m_hBtnCheckUpdate = CreateWindowExW(0, WC_BUTTONW, L"Обновления",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_CHECK_UPDATE), m_hInstance, nullptr);

    m_hBtnStyleToggle = CreateWindowExW(0, WC_BUTTONW,
        (m_uiStyle == UiStyle::LiquidGlass) ? L"Стекло" : L"Графит",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_STYLE_TOGGLE), m_hInstance, nullptr);

    m_hBtnIconToggle = CreateWindowExW(0, WC_BUTTONW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_ICON_TOGGLE), m_hInstance, nullptr);

    m_hBtnNotifications = CreateWindowExW(0, WC_BUTTONW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_NOTIFICATIONS), m_hInstance, nullptr);

    m_hBtnThemeToggle = CreateWindowExW(0, WC_BUTTONW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_THEME_TOGGLE), m_hInstance, nullptr);

    // Header tooltips
    m_hToolTip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        m_hWnd, nullptr, m_hInstance, nullptr);
    SetWindowPos(m_hToolTip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    TOOLINFOW ti{};
    ti.cbSize = sizeof(TOOLINFOW);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = m_hWnd;
    ti.uId = reinterpret_cast<UINT_PTR>(m_hBtnThemeToggle);
    std::wstring tip = m_isDarkMode ? L"Переключить на светлую тему" : L"Переключить на темную тему";
    ti.lpszText = const_cast<LPWSTR>(tip.c_str());
    SendMessageW(m_hToolTip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));

    update_header_button(m_hBtnIconToggle, dark_icon() ? L"Сменить значок на светлый" : L"Сменить значок на тёмный", true);
    update_notification_button(true);

    TOOLINFOW tiStyle{};
    tiStyle.cbSize = sizeof(TOOLINFOW);
    tiStyle.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    tiStyle.hwnd = m_hWnd;
    tiStyle.uId = reinterpret_cast<UINT_PTR>(m_hBtnStyleToggle);
    std::wstring styleTip = (m_uiStyle == UiStyle::LiquidGlass)
        ? L"Стиль интерфейса: Стекло. Нажмите для переключения на Графит"
        : L"Стиль интерфейса: Графит. Нажмите для переключения на Стекло";
    tiStyle.lpszText = const_cast<LPWSTR>(styleTip.c_str());
    SendMessageW(m_hToolTip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tiStyle));

    // 2. Live Telemetry Status Card
    m_hStatusAdapterName = CreateWindowExW(0, L"STATIC", L"Определение сети...",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | SS_CENTERIMAGE,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_STATUS_TITLE), m_hInstance, nullptr);

    m_hStatusDnsList = CreateWindowExW(0, L"STATIC", L"DNS: —",
        WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_ENDELLIPSIS | SS_CENTERIMAGE,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_STATUS_DNS_VAL), m_hInstance, nullptr);

    m_hStatusBadge = CreateWindowExW(0, L"STATIC", L"Режим: проверка...",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | SS_CENTERIMAGE,
        0, 0, 0, 0, m_hWnd, nullptr, m_hInstance, nullptr);

    m_hStatusMatch = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_STATUS_MATCH), m_hInstance, nullptr);

    m_hGraphWnd = CreateWindowExW(0, GRAPH_CLASS_NAME, L"",
        WS_CHILD | WS_VISIBLE,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_GRAPH_VIEW), m_hInstance, this);

    // 3. Network Adapter & Profile Selection
    m_hLblAdapter = CreateWindowExW(0, L"STATIC", L"Сетевой адаптер",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_LABEL_ADAPTER), m_hInstance, nullptr);

    m_hComboAdapter = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_COMBO_ADAPTER), m_hInstance, nullptr);
    attach_combobox_effects(m_hComboAdapter, 201);

    m_hLblProfile = CreateWindowExW(0, L"STATIC", L"Профиль DNS",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_LABEL_PROFILE), m_hInstance, nullptr);

    m_hComboProfile = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_COMBO_PROFILE), m_hInstance, nullptr);
    attach_combobox_effects(m_hComboProfile, 202);

    // IP Address & Pool
    m_hLblIp = CreateWindowExW(0, L"STATIC", L"Адреса DNS",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, m_hWnd, nullptr, m_hInstance, nullptr);

    m_hEditProfileIp = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_READONLY,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_EDIT_PROFILE_IP), m_hInstance, nullptr);

    m_hBtnIpPool = CreateWindowExW(0, WC_BUTTONW, L"Пул IP",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_IP_POOL), m_hInstance, nullptr);

    m_hBtnCopyIp = CreateWindowExW(0, WC_BUTTONW, L"Копировать",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_COPY_IP), m_hInstance, nullptr);

    // DoH Template
    m_hLblDoh = CreateWindowExW(0, L"STATIC", L"DNS over HTTPS (DoH)",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, m_hWnd, nullptr, m_hInstance, nullptr);

    m_hEditProfileDoh = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_READONLY,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_EDIT_PROFILE_DOH), m_hInstance, nullptr);

    m_hBtnCopyDoh = CreateWindowExW(0, WC_BUTTONW, L"Копировать",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_COPY_DOH), m_hInstance, nullptr);

    // Profile Description
    m_hProfileDetails = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, m_hWnd, nullptr, m_hInstance, nullptr);

    // 4. Primary Action
    m_hBtnApply = CreateWindowExW(0, WC_BUTTONW, L"Применить DNS",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_APPLY), m_hInstance, nullptr);

    // 5. Diagnostics Group
    m_hBtnBenchmark = CreateWindowExW(0, WC_BUTTONW, L"Тест задержки",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_BENCHMARK), m_hInstance, nullptr);

    m_hBtnSmartDnsCatalog = CreateWindowExW(0, WC_BUTTONW, L"Каталог SmartDNS",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_SMARTDNS_CATALOG), m_hInstance, nullptr);

    m_hBtnAiCheck = CreateWindowExW(0, WC_BUTTONW, L"Доступность сервисов ИИ",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_AI_CHECK), m_hInstance, nullptr);

    // 6. Profile CRUD & System Utilities Group
    m_hBtnAddProfile = CreateWindowExW(0, WC_BUTTONW, L"Добавить профиль",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_ADD_PROFILE), m_hInstance, nullptr);

    m_hBtnDeleteProfile = CreateWindowExW(0, WC_BUTTONW, L"Удалить профиль",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_DELETE_PROFILE), m_hInstance, nullptr);
    EnableWindow(m_hBtnDeleteProfile, FALSE);

    m_hBtnResetDhcp = CreateWindowExW(0, WC_BUTTONW, L"Сбросить на DHCP",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_RESET_DHCP), m_hInstance, nullptr);

    m_hBtnFlushDns = CreateWindowExW(0, WC_BUTTONW, L"Сбросить DNS-кэш",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_FLUSH_DNS), m_hInstance, nullptr);

    m_hBtnWinNetwork = CreateWindowExW(0, WC_BUTTONW, L"Параметры Ethernet",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, m_hWnd, CtrlId(IDC_BTN_WIN_NETWORK), m_hInstance, nullptr);

    // 7. Quiet Footer Meta
    std::wstring footerVersionStr = L"QuickDNS v" + std::wstring(quickdns::APP_VERSION_W) + L" \u00B7 Portable";
    m_hFooterVersion = CreateWindowExW(0, L"STATIC", footerVersionStr.c_str(),
        WS_CHILD | WS_VISIBLE | SS_CENTER,
        0, 0, 0, 0, m_hWnd, nullptr, m_hInstance, nullptr);

    // Assign fonts across all newly created controls
    setup_fonts();

    // Attach smooth hover/focus effects and hand cursor (IDC_HAND) to all buttons
    attach_button_effects(m_hBtnApply, 1);
    attach_button_effects(m_hBtnBenchmark, 2);
    attach_button_effects(m_hBtnSmartDnsCatalog, 11);
    attach_button_effects(m_hBtnResetDhcp, 3);
    attach_button_effects(m_hBtnWinNetwork, 4);
    attach_button_effects(m_hBtnFlushDns, 5);
    attach_button_effects(m_hBtnAddProfile, 6);
    attach_button_effects(m_hBtnDeleteProfile, 7);
    attach_button_effects(m_hBtnCopyIp, 8);
    attach_button_effects(m_hBtnCopyDoh, 9);
    attach_button_effects(m_hBtnIconToggle, 20);
    attach_button_effects(m_hBtnNotifications, 19);
    attach_button_effects(m_hBtnThemeToggle, 10);
    attach_button_effects(m_hBtnStyleToggle, 18);
    attach_button_effects(m_hBtnCheckUpdate, 15);
    attach_button_effects(m_hBtnIpPool, 16);
    attach_button_effects(m_hBtnAiCheck, 17);
}

void MainWindow::scroll_to(int y) {
    y = (std::clamp)(y, 0, m_scrollMax);
    if (m_scrollY == y) return;
    m_scrollY = y;
    reposition_controls();
}

void MainWindow::reposition_controls() {
    RECT rcClient = {};
    GetClientRect(m_hWnd, &rcClient);
    int clientWidth = rcClient.right - rcClient.left;

    const int marginX = dpi_scale(UiMetrics::MARGIN_MAIN);
    const int contentWidth = clientWidth - (marginX * 2);
    if (contentWidth < dpi_scale(200)) return;

    const int s4  = dpi_scale(UiMetrics::SPACE_4);
    const int s8  = dpi_scale(UiMetrics::SPACE_8);
    const int s12 = dpi_scale(UiMetrics::SPACE_12);
    const int s16 = dpi_scale(UiMetrics::SPACE_16);
    const int lblH = dpi_scale(UiMetrics::LABEL_H);
    const int compactH = dpi_scale(UiMetrics::ROW_COMPACT);
    const int defaultH = dpi_scale(UiMetrics::ROW_DEFAULT);
    const int primaryH = dpi_scale(UiMetrics::BTN_PRIMARY_H);
    const int lineH = dpi_scale(UiMetrics::BODY_LINE_H);

    // Tighten gaps before scrolling. Keep text and hit targets at their normal sizes.
    const bool compact = rcClient.bottom < dpi_scale(WINDOW_CLIENT_HEIGHT);
    const int sectionGap = compact ? s8 : s16;
    const int fieldGap = compact ? s8 : s12;
    const int rowGap = compact ? s4 : s8;
    int y = sectionGap - m_scrollY;

    // 1. Header Row
    const int themeBtnW = compactH;      // 32 x 32 square
    const int styleBtnW = dpi_scale(88); // 88 x 32 icon + label toggle
    const bool narrowHeader = contentWidth < dpi_scale(504);
    const int headerGap = narrowHeader ? s4 : s8;
    const int updateBtnW = dpi_scale(narrowHeader ? 96 : 112);
    const int themeX = marginX + contentWidth - themeBtnW;
    const int bellX = themeX - headerGap - compactH;
    const int iconX = bellX - headerGap - compactH;
    const int styleX = iconX - headerGap - styleBtnW;
    if (m_hBtnIconToggle)
        SetWindowPos(m_hBtnIconToggle, nullptr, iconX, y, compactH, compactH, SWP_NOZORDER);
    const int updateX = styleX - headerGap - updateBtnW;
    if (m_hBtnNotifications) {
        SetWindowPos(m_hBtnNotifications, nullptr, bellX, y, compactH, compactH, SWP_NOZORDER);
    }
    if (m_hBtnThemeToggle) {
        SetWindowPos(m_hBtnThemeToggle, nullptr,
                     themeX, y, themeBtnW, compactH, SWP_NOZORDER);
    }
    if (m_hBtnStyleToggle) {
        SetWindowPos(m_hBtnStyleToggle, nullptr,
                     styleX, y, styleBtnW, compactH, SWP_NOZORDER);
    }
    if (m_hBtnCheckUpdate) {
        SetWindowPos(m_hBtnCheckUpdate, nullptr,
                     updateX, y, updateBtnW, compactH, SWP_NOZORDER);
    }
    if (m_hTitleLabel) {
        int titleW = (std::max)(dpi_scale(120), updateX - s12 - marginX);
        SetWindowPos(m_hTitleLabel, nullptr, marginX, y + s4, titleW, dpi_scale(24), SWP_NOZORDER);
    }
    y += compactH + fieldGap;

    // 2. Live Telemetry Status Card
    const int cardH = 4 * lineH + 2 * sectionGap;
    m_rcStatusCard = { marginX, y, marginX + contentWidth, y + cardH };

    const int graphH = cardH - 2 * sectionGap;
    int graphW = (std::clamp)(contentWidth / 3, dpi_scale(160), dpi_scale(240));
    const int graphX = m_rcStatusCard.right - s16 - graphW;
    const int graphY = y + sectionGap;

    // Dedicated 16px leading gutter for 6px signature live node dot; all 4 rows align at marginX + 32
    const int textLeft = marginX + s16 + s16;
    const int leftInfoW = (std::max)(dpi_scale(80), graphX - s16 - textLeft);
    int rowY = y + sectionGap;
    m_rcStatusDot = { marginX + s16, rowY, marginX + s16 + s16, rowY + lineH };

    if (m_hStatusAdapterName) SetWindowPos(m_hStatusAdapterName, nullptr, textLeft, rowY, leftInfoW, lineH, SWP_NOZORDER);
    rowY += lineH;
    if (m_hStatusDnsList) SetWindowPos(m_hStatusDnsList, nullptr, textLeft, rowY, leftInfoW, lineH, SWP_NOZORDER);
    rowY += lineH;
    if (m_hStatusBadge) SetWindowPos(m_hStatusBadge, nullptr, textLeft, rowY, leftInfoW, lineH, SWP_NOZORDER);
    rowY += lineH;
    if (m_hStatusMatch) SetWindowPos(m_hStatusMatch, nullptr, textLeft, rowY, leftInfoW, lineH, SWP_NOZORDER);

    if (m_hGraphWnd) {
        SetWindowPos(m_hGraphWnd, nullptr, graphX, graphY, graphW, graphH, SWP_NOZORDER);
        InvalidateRect(m_hGraphWnd, nullptr, TRUE);
    }

    y += cardH + sectionGap;
    m_sepY = y;
    y += sectionGap;

    // ComboBox exact closed height = 36px, dropdown row = 32px
    const int comboFrame = 2 * GetSystemMetrics(SM_CYFIXEDFRAME);
    const int comboSelH = (std::max)(dpi_scale(20), defaultH - comboFrame);

    // 3. Network Adapter Selector
    if (m_hLblAdapter) SetWindowPos(m_hLblAdapter, nullptr, marginX, y, contentWidth, lblH, SWP_NOZORDER);
    y += lblH + s4;
    if (m_hComboAdapter) {
        SendMessageW(m_hComboAdapter, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), comboSelH);
        SendMessageW(m_hComboAdapter, CB_SETITEMHEIGHT, 0, compactH);
        SetWindowPos(m_hComboAdapter, nullptr, marginX, y, contentWidth, dpi_scale(256), SWP_NOZORDER);
    }
    y += defaultH + fieldGap;

    // 4. DNS Profile Selector
    if (m_hLblProfile) SetWindowPos(m_hLblProfile, nullptr, marginX, y, contentWidth, lblH, SWP_NOZORDER);
    y += lblH + s4;
    if (m_hComboProfile) {
        SendMessageW(m_hComboProfile, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), comboSelH);
        SendMessageW(m_hComboProfile, CB_SETITEMHEIGHT, 0, compactH);
        SetWindowPos(m_hComboProfile, nullptr, marginX, y, contentWidth, dpi_scale(256), SWP_NOZORDER);
    }
    y += defaultH + fieldGap;

    // Endpoint Read-Only Rows (H = 32, uniform 8px gaps, 12px text inset matching combos)
    const int btnCopyW = dpi_scale(104);
    const int btnPoolW = dpi_scale(88);
    const int copyX = marginX + contentWidth - btnCopyW;
    const int editW = (std::max)(dpi_scale(100), contentWidth - btnCopyW - s8);
    const int ipEditW = (std::max)(dpi_scale(80), editW - btnPoolW - s8);
    const int poolX = marginX + ipEditW + s8;
    const int editInnerH = dpi_scale(18);
    const int editPadY = (compactH - editInnerH) / 2;

    // IP Row
    if (m_hLblIp) SetWindowPos(m_hLblIp, nullptr, marginX, y, contentWidth, lblH, SWP_NOZORDER);
    y += lblH + s4;
    m_rcIpField = { marginX, y, marginX + ipEditW, y + compactH };
    if (m_hEditProfileIp) {
        SetWindowPos(m_hEditProfileIp, nullptr,
                     m_rcIpField.left + s12, m_rcIpField.top + editPadY,
                     (std::max)(dpi_scale(40), ipEditW - 2 * s12), editInnerH, SWP_NOZORDER);
    }
    if (m_hBtnIpPool) SetWindowPos(m_hBtnIpPool, nullptr, poolX, y, btnPoolW, compactH, SWP_NOZORDER);
    if (m_hBtnCopyIp) SetWindowPos(m_hBtnCopyIp, nullptr, copyX, y, btnCopyW, compactH, SWP_NOZORDER);
    y += compactH + fieldGap;

    // DoH Row
    if (m_hLblDoh) SetWindowPos(m_hLblDoh, nullptr, marginX, y, contentWidth, lblH, SWP_NOZORDER);
    y += lblH + s4;
    m_rcDohField = { marginX, y, marginX + editW, y + compactH };
    if (m_hEditProfileDoh) {
        SetWindowPos(m_hEditProfileDoh, nullptr,
                     m_rcDohField.left + s12, m_rcDohField.top + editPadY,
                     (std::max)(dpi_scale(40), editW - 2 * s12), editInnerH, SWP_NOZORDER);
    }
    if (m_hBtnCopyDoh) SetWindowPos(m_hBtnCopyDoh, nullptr, copyX, y, btnCopyW, compactH, SWP_NOZORDER);
    y += compactH + rowGap;

    // Profile Description
    const int detailsH = dpi_scale(32);
    if (m_hProfileDetails) SetWindowPos(m_hProfileDetails, nullptr, marginX, y, contentWidth, detailsH, SWP_NOZORDER);
    y += detailsH + fieldGap;

    // 5. Primary Action
    if (m_hBtnApply) SetWindowPos(m_hBtnApply, nullptr, marginX, y, contentWidth, primaryH, SWP_NOZORDER);
    y += primaryH + sectionGap;

    // 2-Column Grid Math (exact right-edge alignment even on odd resize widths)
    const int col1W = (contentWidth - s8) / 2;
    const int col2X = marginX + col1W + s8;
    const int col2W = contentWidth - col1W - s8;

    // 6. Diagnostics Group
    if (m_hBtnBenchmark) SetWindowPos(m_hBtnBenchmark, nullptr, marginX, y, col1W, defaultH, SWP_NOZORDER);
    if (m_hBtnSmartDnsCatalog) SetWindowPos(m_hBtnSmartDnsCatalog, nullptr, col2X, y, col2W, defaultH, SWP_NOZORDER);
    y += defaultH + rowGap;

    if (m_hBtnAiCheck) SetWindowPos(m_hBtnAiCheck, nullptr, marginX, y, contentWidth, defaultH, SWP_NOZORDER);
    y += defaultH + sectionGap;

    // 7. Profile CRUD & System Utilities Group
    if (m_hBtnAddProfile) SetWindowPos(m_hBtnAddProfile, nullptr, marginX, y, col1W, defaultH, SWP_NOZORDER);
    if (m_hBtnDeleteProfile) SetWindowPos(m_hBtnDeleteProfile, nullptr, col2X, y, col2W, defaultH, SWP_NOZORDER);
    y += defaultH + rowGap;

    // 3-Column System Row (exact right-edge alignment)
    const int triW1 = (contentWidth - 2 * s8) / 3;
    const int triW2 = (contentWidth - 2 * s8) / 3;
    const int triW3 = contentWidth - triW1 - triW2 - 2 * s8;
    const int triX2 = marginX + triW1 + s8;
    const int triX3 = triX2 + triW2 + s8;

    if (m_hBtnResetDhcp) SetWindowPos(m_hBtnResetDhcp, nullptr, marginX, y, triW1, defaultH, SWP_NOZORDER);
    if (m_hBtnFlushDns) SetWindowPos(m_hBtnFlushDns, nullptr, triX2, y, triW2, defaultH, SWP_NOZORDER);
    if (m_hBtnWinNetwork) SetWindowPos(m_hBtnWinNetwork, nullptr, triX3, y, triW3, defaultH, SWP_NOZORDER);
    y += defaultH + sectionGap;

    // 8. Footer Meta
    if (m_hFooterVersion) SetWindowPos(m_hFooterVersion, nullptr, marginX, y, contentWidth, lblH, SWP_NOZORDER);

    const int contentHeight = y + m_scrollY + lblH + sectionGap;
    m_scrollMax = (std::max)(0, contentHeight - static_cast<int>(rcClient.bottom));
    if (m_scrollY > m_scrollMax) {
        scroll_to(m_scrollMax);
        return;
    }
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    info.nMax = contentHeight - 1;
    info.nPage = static_cast<UINT>(rcClient.bottom);
    info.nPos = m_scrollY;
    SetScrollInfo(m_hWnd, SB_VERT, &info, TRUE);

    InvalidateRect(m_hWnd, nullptr, TRUE);
}

COLORREF MainWindow::get_status_node_color(const quickdns::ColorPalette& pal) const {
    if (m_selectedAdapterIndex < 0 || m_selectedAdapterIndex >= static_cast<int>(m_adapters.size()) ||
        !m_adapters[m_selectedAdapterIndex].is_connected) {
        return pal.accentRed;
    }
    const int pingMs = m_currentPingMs.load(std::memory_order_acquire);
    if (pingMs >= 0 && pingMs < 60) {
        return pal.accentGreen;
    }
    if (pingMs >= 60 && pingMs <= 150) {
        return pal.accentAmber;
    }
    if (pingMs > 150) {
        return pal.accentRed;
    }
    bool hasSamples = false;
    {
        std::lock_guard<std::mutex> lock(const_cast<std::mutex&>(m_historyMutex));
        hasSamples = !m_latencyHistory.empty();
    }
    return hasSamples ? pal.accentRed : pal.textMuted;
}

void MainWindow::invalidate_status_node() {
    if (m_hWnd && IsWindow(m_hWnd) &&
        m_rcStatusDot.right > m_rcStatusDot.left &&
        m_rcStatusDot.bottom > m_rcStatusDot.top) {
        InvalidateRect(m_hWnd, &m_rcStatusDot, FALSE);
    }
}

void MainWindow::draw_header_icon_button(DRAWITEMSTRUCT* pDis) {
    if (!pDis) return;

    HDC hdc = pDis->hDC;
    RECT rc = pDis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    const float dpiScale = static_cast<float>(m_dpi) / 96.0f;

    auto* anim = reinterpret_cast<ButtonAnimationState*>(GetPropW(pDis->hwndItem, L"QuickDnsAnim"));
    float hoverVal = anim ? anim->hover : 0.0f;
    bool isHovered = (anim && anim->isTracking) || hoverVal > 0.01f;
    bool isPressed = (pDis->itemState & ODS_SELECTED) || (anim && anim->isPressed);
    bool isDisabled = (pDis->itemState & ODS_DISABLED) != 0;
    bool hasFocus = ((pDis->itemState & ODS_FOCUS) != 0) || (GetFocus() == pDis->hwndItem);

    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

    {
        Gdiplus::Graphics g(hdcMem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        paint_child_canvas_backdrop(g, pDis->hwndItem, pal);

        const float radius = ControlRadius(m_uiStyle) * dpiScale;
        Gdiplus::RectF btnRect(0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);

        DrawControlSurface(g, btnRect, radius, pal, m_isDarkMode, m_uiStyle,
                           false, isHovered, isPressed, isDisabled, hoverVal, dpiScale);

        if (hasFocus && !isDisabled) {
            DrawFocusRing(g, pal, btnRect, radius, dpiScale);
        }

        // Monochrome 16px, 1.5px-stroke line icon in textSecondary -> textPrimary
        COLORREF iconRef = isDisabled
            ? pal.textDisabled
            : LerpColor(pal.textSecondary, pal.textPrimary, hoverVal);
        Gdiplus::Pen iconPen(ToGdip(iconRef), UiMetrics::ICON_STROKE * dpiScale);
        iconPen.SetStartCap(Gdiplus::LineCapRound);
        iconPen.SetEndCap(Gdiplus::LineCapRound);
        iconPen.SetLineJoin(Gdiplus::LineJoinRound);

        const float cx = static_cast<float>(w) * 0.5f;
        const float cy = static_cast<float>(h) * 0.5f;

        if (pDis->CtlID == IDC_BTN_ICON_TOGGLE) {
            const int size = dpi_scale(24);
            if (auto icon = app_icon(m_hInstance, dark_icon(), m_dpi, 24)) {
                HDC target = g.GetHDC();
                DrawIconEx(target, (w - size) / 2, (h - size) / 2, icon, size, size, 0, nullptr, DI_NORMAL);
                g.ReleaseHDC(target);
            }
        } else if (pDis->CtlID == IDC_BTN_NOTIFICATIONS) {
            g.TranslateTransform(cx, cy);
            g.ScaleTransform(dpiScale, dpiScale);
            iconPen.SetWidth(UiMetrics::ICON_STROKE);
            Gdiplus::GraphicsPath bell;
            bell.AddArc(-4.5f, -5.75f, 9.0f, 9.0f, 180.0f, 180.0f);
            bell.AddBezier(4.5f, -1.25f, 4.5f, 1.5f, 5.0f, 2.5f, 6.0f, 4.0f);
            bell.AddLine(6.0f, 4.0f, -6.0f, 4.0f);
            bell.AddBezier(-6.0f, 4.0f, -5.0f, 2.5f, -4.5f, 1.5f, -4.5f, -1.25f);
            bell.CloseFigure();
            g.DrawPath(&iconPen, &bell);
            g.DrawLine(&iconPen, 0.0f, -7.0f, 0.0f, -5.75f);
            g.DrawArc(&iconPen, -1.5f, 4.0f, 3.0f, 3.0f, 30.0f, 120.0f);
            if (!m_configManager->notifications_enabled()) {
                g.DrawLine(&iconPen, -7.0f, -7.0f, 7.0f, 7.0f);
            }
        } else if (m_isDarkMode) {
            // Line Sun (16px box, 1.5px stroke)
            float rCore = 3.25f * dpiScale;
            g.DrawEllipse(&iconPen, cx - rCore, cy - rCore, rCore * 2.0f, rCore * 2.0f);

            float rInner = 5.5f * dpiScale;
            float rOuter = 7.25f * dpiScale;
            for (int i = 0; i < 8; ++i) {
                float angle = i * (3.14159265f / 4.0f);
                g.DrawLine(&iconPen,
                           cx + std::cos(angle) * rInner, cy + std::sin(angle) * rInner,
                           cx + std::cos(angle) * rOuter, cy + std::sin(angle) * rOuter);
            }
        } else {
            // Line Crescent Moon (16px box, 1.5px stroke)
            Gdiplus::GraphicsPath moonPath;
            float r = 6.25f * dpiScale;
            moonPath.AddArc(cx - r, cy - r, r * 2.0f, r * 2.0f, -75.0f, 250.0f);
            moonPath.AddArc(cx - r * 0.45f, cy - r * 0.85f, r * 1.45f, r * 1.45f, 155.0f, -195.0f);
            moonPath.CloseFigure();
            g.DrawPath(&iconPen, &moonPath);
        }
    }

    BitBlt(hdc, rc.left, rc.top, w, h, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
}

void MainWindow::draw_style_toggle_button(DRAWITEMSTRUCT* pDis) {
    if (!pDis) return;

    HDC hdc = pDis->hDC;
    RECT rc = pDis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    const float dpiScale = static_cast<float>(m_dpi) / 96.0f;

    auto* anim = reinterpret_cast<ButtonAnimationState*>(GetPropW(pDis->hwndItem, L"QuickDnsAnim"));
    float hoverVal = anim ? anim->hover : 0.0f;
    bool isHovered = (anim && anim->isTracking) || hoverVal > 0.01f;
    bool isPressed = (pDis->itemState & ODS_SELECTED) || (anim && anim->isPressed);
    bool isDisabled = (pDis->itemState & ODS_DISABLED) != 0;
    bool hasFocus = ((pDis->itemState & ODS_FOCUS) != 0) || (GetFocus() == pDis->hwndItem);
    const bool isGlass = (m_uiStyle == UiStyle::LiquidGlass);

    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

    {
        Gdiplus::Graphics g(hdcMem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        paint_child_canvas_backdrop(g, pDis->hwndItem, pal);

        const float radius = ControlRadius(m_uiStyle) * dpiScale;
        Gdiplus::RectF btnRect(0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);

        DrawControlSurface(g, btnRect, radius, pal, m_isDarkMode, m_uiStyle,
                           false, isHovered, isPressed, isDisabled, hoverVal, dpiScale);

        if (hasFocus && !isDisabled) {
            DrawFocusRing(g, pal, btnRect, radius, dpiScale);
        }

        // 16px / 1.5px-stroke vector icon on the left (10px inset + 8px half-icon = 18px center)
        COLORREF iconRef = isDisabled
            ? pal.textDisabled
            : (isGlass
                ? LerpColor(pal.accentText, pal.textPrimary, hoverVal * 0.25f)
                : LerpColor(pal.textSecondary, pal.textPrimary, hoverVal));
        Gdiplus::Pen iconPen(ToGdip(iconRef), UiMetrics::ICON_STROKE * dpiScale);
        iconPen.SetStartCap(Gdiplus::LineCapRound);
        iconPen.SetEndCap(Gdiplus::LineCapRound);
        iconPen.SetLineJoin(Gdiplus::LineJoinRound);

        const float cx = 18.0f * dpiScale;
        const float cy = static_cast<float>(h) * 0.5f;

        if (isGlass) {
            // Optical frosted lens tile (16px box, 1.5px stroke)
            const float halfBox = 5.5f * dpiScale;
            Gdiplus::RectF lensRect(cx - halfBox, cy - halfBox, halfBox * 2.0f, halfBox * 2.0f);
            Gdiplus::GraphicsPath lensPath;
            AddRoundedRect(lensPath, lensRect, 3.0f * dpiScale);
            g.DrawPath(&iconPen, &lensPath);

            // Two crisp diagonal specular catch-light strokes inside the lens
            g.DrawLine(&iconPen,
                       cx - 2.25f * dpiScale, cy + 0.75f * dpiScale,
                       cx + 0.75f * dpiScale, cy - 2.25f * dpiScale);
            g.DrawLine(&iconPen,
                       cx + 0.25f * dpiScale, cy + 2.25f * dpiScale,
                       cx + 2.25f * dpiScale, cy + 0.25f * dpiScale);
        } else {
            // Matte stacked layers icon (16px box, 1.5px stroke)
            Gdiplus::PointF topLayer[4] = {
                Gdiplus::PointF(cx,                   cy - 5.25f * dpiScale),
                Gdiplus::PointF(cx + 6.0f * dpiScale, cy - 2.0f * dpiScale),
                Gdiplus::PointF(cx,                   cy + 1.25f * dpiScale),
                Gdiplus::PointF(cx - 6.0f * dpiScale, cy - 2.0f * dpiScale)
            };
            g.DrawPolygon(&iconPen, topLayer, 4);

            Gdiplus::PointF bottomLayer[3] = {
                Gdiplus::PointF(cx - 6.0f * dpiScale, cy + 2.0f * dpiScale),
                Gdiplus::PointF(cx,                   cy + 5.25f * dpiScale),
                Gdiplus::PointF(cx + 6.0f * dpiScale, cy + 2.0f * dpiScale)
            };
            g.DrawLines(&iconPen, bottomLayer, 3);
        }
    }

    const wchar_t* label = isGlass ? L"Стекло" : L"Графит";
    COLORREF textCol = isDisabled ? pal.textDisabled : pal.btnUtilText;
    SetBkMode(hdcMem, TRANSPARENT);
    SetTextColor(hdcMem, textCol);
    HGDIOBJ oldFont = SelectObject(hdcMem, m_hFontSmall);

    RECT rcText = { dpi_scale(32), 0, w - dpi_scale(8), h };
    DrawTextW(hdcMem, label, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdcMem, oldFont);

    BitBlt(hdc, rc.left, rc.top, w, h, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
}

void MainWindow::draw_custom_button(DRAWITEMSTRUCT* pDis) {
    if (!pDis) return;

    HDC hdc = pDis->hDC;
    RECT rc = pDis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    const float dpiScale = static_cast<float>(m_dpi) / 96.0f;

    auto* anim = reinterpret_cast<ButtonAnimationState*>(GetPropW(pDis->hwndItem, L"QuickDnsAnim"));
    float hoverVal = anim ? anim->hover : 0.0f;
    bool isHovered  = (anim && anim->isTracking) || hoverVal > 0.01f;
    bool isPressed  = (pDis->itemState & ODS_SELECTED) || (anim && anim->isPressed);
    bool isDisabled = (pDis->itemState & ODS_DISABLED) != 0;
    bool hasFocus   = ((pDis->itemState & ODS_FOCUS) != 0) || (GetFocus() == pDis->hwndItem);
    bool isPrimary  = (pDis->CtlID == IDC_BTN_APPLY);
    bool isDestructive = (pDis->CtlID == IDC_BTN_DELETE_PROFILE);

    COLORREF textCol;
    if (isPrimary) {
        textCol = isDisabled ? pal.textDisabled : pal.btnPrimaryText;
    } else {
        if (isDisabled) {
            textCol = pal.textDisabled;
        } else {
            textCol = isDestructive ? LerpColor(pal.textSecondary, pal.accentRed, hoverVal) : pal.btnUtilText;
        }
    }

    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

    RECT rcMem = { 0, 0, w, h };

    wchar_t btnText[128] = {};
    GetWindowTextW(pDis->hwndItem, btnText, _countof(btnText));
    const bool drawPoolChevron = (pDis->CtlID == IDC_BTN_IP_POOL && !m_isVerifyingSmartDns.load());

    {
        Gdiplus::Graphics g(hdcMem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        paint_child_canvas_backdrop(g, pDis->hwndItem, pal);

        const float radius = ControlRadius(m_uiStyle) * dpiScale;
        Gdiplus::RectF btnRect(0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);

        DrawControlSurface(g, btnRect, radius, pal, m_isDarkMode, m_uiStyle,
                           isPrimary, isHovered, isPressed, isDisabled, hoverVal, dpiScale);

        if (isDestructive && !isDisabled && hoverVal > 0.01f) {
            Gdiplus::GraphicsPath btnPath;
            AddRoundedRect(btnPath, btnRect, radius);
            COLORREF bCol = LerpColor(pal.btnUtilBorder, pal.accentRed, hoverVal * 0.7f);
            Gdiplus::Pen destPen(ToGdip(bCol), UiMetrics::HAIRLINE_PX * dpiScale);
            g.DrawPath(&destPen, &btnPath);
        }

        if (hasFocus && !isDisabled) {
            DrawFocusRing(g, pal, btnRect, radius, dpiScale);
        }

        if (drawPoolChevron) {
            COLORREF chevCol = isDisabled ? pal.textDisabled : LerpColor(pal.textSecondary, pal.textPrimary, hoverVal);
            DrawChevronDown(g, static_cast<float>(w) - 14.0f * dpiScale, static_cast<float>(h) * 0.5f, dpiScale, chevCol);
        }
    }

    SetBkMode(hdcMem, TRANSPARENT);
    SetTextColor(hdcMem, textCol);
    const bool isCompactBtn = (pDis->CtlID == IDC_BTN_COPY_IP ||
                               pDis->CtlID == IDC_BTN_COPY_DOH ||
                               pDis->CtlID == IDC_BTN_IP_POOL ||
                               pDis->CtlID == IDC_BTN_CHECK_UPDATE);
    HFONT textFont = isPrimary ? m_hFontMedium : (isCompactBtn ? m_hFontSmall : m_hFontRegular);
    HGDIOBJ oldFont = SelectObject(hdcMem, textFont);

    RECT rcText = rcMem;
    if (drawPoolChevron) {
        rcText.right -= dpi_scale(14);
    }
    DrawTextW(hdcMem, btnText, -1, &rcText, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdcMem, oldFont);

    BitBlt(hdc, rc.left, rc.top, w, h, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
}

void MainWindow::draw_combobox_item(DRAWITEMSTRUCT* pDis) {
    if (!pDis || pDis->itemID == static_cast<UINT>(-1)) return;

    HDC hdc = pDis->hDC;
    RECT rc = pDis->rcItem;
    auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    const float dpiScale = static_cast<float>(m_dpi) / 96.0f;

    bool isSelected = (pDis->itemState & ODS_SELECTED) != 0;
    bool isSmart = (pDis->hwndItem == m_hComboProfile && pDis->itemID < m_profiles.size() && m_profiles[pDis->itemID].is_smart_dns);

    if (m_uiStyle == UiStyle::LiquidGlass) {
        HBRUSH hbrBase = CreateSolidBrush(pal.cardBg);
        FillRect(hdc, &rc, hbrBase);
        DeleteObject(hbrBase);

        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        if (isSelected) {
            const float padX = 4.0f * dpiScale;
            const float padY = 2.0f * dpiScale;
            Gdiplus::RectF selRect(
                static_cast<float>(rc.left) + padX,
                static_cast<float>(rc.top) + padY,
                static_cast<float>(rc.right - rc.left) - 2.0f * padX,
                static_cast<float>(rc.bottom - rc.top) - 2.0f * padY);
            if (selRect.Width > 2.0f && selRect.Height > 2.0f) {
                const float selRad = TagRadius(m_uiStyle) * dpiScale;
                Gdiplus::GraphicsPath selPath;
                AddRoundedRect(selPath, selRect, selRad);
                Gdiplus::SolidBrush selFill(ToGdip(m_isDarkMode ? pal.surfaceRaised : pal.surfaceHover));
                g.FillPath(&selFill, &selPath);
                Gdiplus::Pen selBorder(ToGdip(pal.cardBorder, m_isDarkMode ? 190 : 210), UiMetrics::HAIRLINE_PX * dpiScale);
                g.DrawPath(&selBorder, &selPath);

                // Left cobalt accent bar inside selected glass row
                Gdiplus::RectF barRect(selRect.X + 1.0f * dpiScale, selRect.Y + 4.0f * dpiScale,
                                       2.5f * dpiScale, (std::max)(4.0f, selRect.Height - 8.0f * dpiScale));
                Gdiplus::GraphicsPath barPath;
                AddRoundedRect(barPath, barRect, 1.25f * dpiScale);
                Gdiplus::SolidBrush barBrush(ToGdip(pal.accentBlue));
                g.FillPath(&barBrush, &barPath);
            }
        }

        if (isSmart) {
            const float tagW = 64.0f * dpiScale;
            const float tagH = 18.0f * dpiScale;
            const float tagX = static_cast<float>(rc.right) - dpi_scale_f(static_cast<float>(UiMetrics::SPACE_12)) - tagW;
            const float tagY = static_cast<float>(rc.top) + 0.5f * (static_cast<float>(rc.bottom - rc.top) - tagH);
            Gdiplus::RectF tagRect(tagX, tagY, tagW, tagH);
            Gdiplus::GraphicsPath tagPath;
            AddRoundedRect(tagPath, tagRect, TagRadius(m_uiStyle) * dpiScale);
            Gdiplus::SolidBrush tagFill(ToGdip(isSelected ? pal.cardBg : pal.surfaceRaised));
            Gdiplus::Pen tagBorder(ToGdip(pal.cardBorder), UiMetrics::HAIRLINE_PX * dpiScale);
            g.FillPath(&tagFill, &tagPath);
            g.DrawPath(&tagBorder, &tagPath);
        }
    } else {
        COLORREF bgCol = isSelected
            ? (m_isDarkMode ? pal.surfaceRaised : pal.surfaceHover)
            : pal.cardBg;

        HBRUSH hbr = CreateSolidBrush(bgCol);
        FillRect(hdc, &rc, hbr);
        DeleteObject(hbr);

        if (isSelected) {
            RECT rcBar = { rc.left, rc.top + dpi_scale(4), rc.left + dpi_scale(2), rc.bottom - dpi_scale(4) };
            HBRUSH hbrBar = CreateSolidBrush(pal.accentBlue);
            FillRect(hdc, &rcBar, hbrBar);
            DeleteObject(hbrBar);
        }
    }

    int textLen = ComboBox_GetLBTextLen(pDis->hwndItem, pDis->itemID);
    std::wstring text;
    if (textLen > 0) {
        text.resize(static_cast<size_t>(textLen));
        ComboBox_GetLBText(pDis->hwndItem, pDis->itemID, text.data());
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, pal.textPrimary);
    HGDIOBJ oldFont = SelectObject(hdc, m_hFontRegular);

    RECT rcText = rc;
    rcText.left += dpi_scale(UiMetrics::SPACE_12);
    rcText.right -= dpi_scale(UiMetrics::SPACE_12);

    if (isSmart) {
        rcText.right -= dpi_scale(76);
    }

    DrawTextW(hdc, text.c_str(), -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    if (isSmart) {
        SelectObject(hdc, m_hFontMonoSmall);
        SetTextColor(hdc, (m_uiStyle == UiStyle::LiquidGlass) ? pal.accentText : pal.textMuted);
        if (m_uiStyle == UiStyle::LiquidGlass) {
            RECT rcBadge = {
                rc.right - dpi_scale(UiMetrics::SPACE_12 + 64),
                rc.top,
                rc.right - dpi_scale(UiMetrics::SPACE_12),
                rc.bottom
            };
            DrawTextW(hdc, L"SmartDNS", -1, &rcBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            RECT rcBadge = rc;
            rcBadge.right -= dpi_scale(UiMetrics::SPACE_12);
            DrawTextW(hdc, L"SmartDNS", -1, &rcBadge, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }

    SelectObject(hdc, oldFont);
}

void MainWindow::draw_sparkline(HWND hWnd, HDC hdc) {
    RECT rc;
    GetClientRect(hWnd, &rc);
    int width = rc.right - rc.left;
    int height = rc.bottom - rc.top;
    if (width <= 0 || height <= 0) return;

    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbmMem = CreateCompatibleBitmap(hdc, width, height);
    HGDIOBJ oldBmp = SelectObject(hdcMem, hbmMem);

    std::vector<int> history;
    {
        std::lock_guard<std::mutex> lock(m_historyMutex);
        history = m_latencyHistory;
    }
    const int currentPing = m_currentPingMs.load(std::memory_order_acquire);
    const float dpiScale = static_cast<float>(m_dpi) / 96.0f;

    float plotTop    = dpi_scale_f(28.0f);
    float plotBottom = static_cast<float>(height) - dpi_scale_f(8.0f);
    float plotLeft   = dpi_scale_f(12.0f);
    float plotRight  = static_cast<float>(width) - dpi_scale_f(12.0f);
    float plotHeight = plotBottom - plotTop;
    float plotWidth  = plotRight - plotLeft;
    const int maxMs = LatencyCeiling(history);

    auto pal = GetPalette(m_isDarkMode, m_uiStyle);
    COLORREF lineColRef = pal.graphLine;
    if (currentPing >= 0 && currentPing < 60) {
        lineColRef = pal.accentGreen;
    } else if (currentPing >= 60 && currentPing <= 150) {
        lineColRef = pal.accentAmber;
    } else if (currentPing > 150) {
        lineColRef = pal.accentRed;
    }
    Gdiplus::Color lineColor = ToGdip(lineColRef);

    {
        Gdiplus::Graphics g(hdcMem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        if (m_uiStyle == UiStyle::LiquidGlass && m_hWnd) {
            RECT rcClient{}, rcGraph{};
            if (GetClientRect(m_hWnd, &rcClient) && GetWindowRect(hWnd, &rcGraph)) {
                MapWindowPoints(nullptr, m_hWnd, reinterpret_cast<LPPOINT>(&rcGraph), 2);
                Gdiplus::GraphicsState st = g.Save();
                g.TranslateTransform(-static_cast<float>(rcGraph.left), -static_cast<float>(rcGraph.top));
                PaintWindowCanvas(g, rcClient, pal, m_isDarkMode, m_uiStyle);
                const float cardW = static_cast<float>(m_rcStatusCard.right - m_rcStatusCard.left);
                const float cardH = static_cast<float>(m_rcStatusCard.bottom - m_rcStatusCard.top);
                if (cardW > 4.0f && cardH > 4.0f) {
                    Gdiplus::RectF cardRect(
                        static_cast<float>(m_rcStatusCard.left) + 0.5f,
                        static_cast<float>(m_rcStatusCard.top) + 0.5f,
                        cardW - 1.0f,
                        cardH - 1.0f);
                    DrawSurfaceCard(g, cardRect, CardRadius(m_uiStyle) * dpiScale,
                                    pal, m_isDarkMode, m_uiStyle, false, dpiScale);
                }
                g.Restore(st);
            } else {
                g.Clear(ToGdip(pal.cardBg));
            }
        } else {
            g.Clear(ToGdip(pal.cardBg));
        }

        // 1. Recessed sparkline well with nested radius (NestedRadius(CardRadius(style), 16))
        const float wellRadius = NestedRadius(CardRadius(m_uiStyle), static_cast<float>(UiMetrics::CARD_PAD)) * dpiScale;
        const Gdiplus::RectF wellRect(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
        Gdiplus::GraphicsPath contPath;
        AddRoundedRect(contPath, wellRect, wellRadius);
        Gdiplus::SolidBrush contBrush(ToGdip(pal.graphBg));
        g.FillPath(&contBrush, &contPath);

        if (m_uiStyle == UiStyle::LiquidGlass) {
            // Subtle bottom-edge catch-light for recessed optical glass well
            Gdiplus::GraphicsState st = g.Save();
            g.SetClip(&contPath, Gdiplus::CombineModeIntersect);
            Gdiplus::Pen botCatch(ToGdip(pal.btnPrimaryText, m_isDarkMode ? 24 : 150), UiMetrics::HAIRLINE_PX * dpiScale);
            g.DrawLine(&botCatch, wellRect.X + wellRadius, wellRect.GetBottom() - 0.5f,
                       wellRect.GetRight() - wellRadius, wellRect.GetBottom() - 0.5f);
            g.Restore(st);

            Gdiplus::Pen contPen(ToGdip(pal.graphBorder), UiMetrics::HAIRLINE_PX * dpiScale);
            g.DrawPath(&contPen, &contPath);
        } else {
            Gdiplus::Pen contPen(HairlineGdipColor(pal), UiMetrics::HAIRLINE_PX * dpiScale);
            g.DrawPath(&contPen, &contPath);
        }

        if (plotWidth > 2.0f && plotHeight > 2.0f) {
            // 2. Quiet dashed reference lines at 50ms and 100ms
            Gdiplus::Pen gridPen(ToGdip(pal.graphGrid, 140), UiMetrics::HAIRLINE_PX * dpiScale);
            gridPen.SetDashStyle(Gdiplus::DashStyleDash);

            if (maxMs >= 50) {
                float y50 = plotBottom - (50.0f * plotHeight / static_cast<float>(maxMs));
                g.DrawLine(&gridPen, plotLeft, y50, plotRight, y50);
            }
            if (maxMs >= 100) {
                float y100 = plotBottom - (100.0f * plotHeight / static_cast<float>(maxMs));
                g.DrawLine(&gridPen, plotLeft, y100, plotRight, y100);
            }

            // 3. Oscilloscope trace & subtle 10% area tint (no outer glow halo)
            DrawLatencyTrace(g, history, Gdiplus::RectF(plotLeft, plotTop, plotWidth, plotHeight),
                             lineColor, 1.75f * dpiScale, 2.5f * dpiScale, true);
        }
    }

    // The sample interval varies with lookup time.
    SetBkMode(hdcMem, TRANSPARENT);
    SetTextColor(hdcMem, pal.textMuted);
    HGDIOBJ oldFont = SelectObject(hdcMem, m_hFontSmall);

    RECT rcTitle = { dpi_scale(UiMetrics::SPACE_12), dpi_scale(UiMetrics::SPACE_8),
                     width - dpi_scale(UiMetrics::SPACE_12), dpi_scale(24) };
    DrawTextW(hdcMem, L"Отклик", -1, &rcTitle, DT_LEFT | DT_TOP | DT_SINGLELINE);

    // Top-right tabular mono latency figure (unified "< 1 мс" format)
    std::wstring valStr;
    COLORREF valCol = pal.textMuted;
    if (currentPing > 0) {
        valStr = std::to_wstring(currentPing) + L" мс";
        if (currentPing < 60) valCol = pal.accentGreen;
        else if (currentPing <= 150) valCol = pal.accentAmber;
        else valCol = pal.accentRed;
    } else if (currentPing == 0) {
        valStr = L"< 1 мс";
        valCol = pal.accentGreen;
    } else {
        valStr = history.empty() ? L"—" : L"Тайм-аут";
        valCol = history.empty() ? pal.textMuted : pal.accentRed;
    }

    SetTextColor(hdcMem, valCol);
    SelectObject(hdcMem, m_hFontMonospace);
    RECT rcVal = { width - dpi_scale(84), dpi_scale(8),
                   width - dpi_scale(UiMetrics::SPACE_12), dpi_scale(24) };
    DrawTextW(hdcMem, valStr.c_str(), -1, &rcVal, DT_RIGHT | DT_TOP | DT_SINGLELINE);

    SelectObject(hdcMem, oldFont);

    BitBlt(hdc, 0, 0, width, height, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
}

void MainWindow::update_ping_target_ip() {
    std::string targetIp;
    std::string targetDoh;
    if (m_selectedAdapterIndex >= 0 && m_selectedAdapterIndex < static_cast<int>(m_adapters.size())) {
        const auto& adp = m_adapters[m_selectedAdapterIndex];
        if (!adp.dns_ipv4.empty()) {
            targetIp = wide_to_utf8(adp.dns_ipv4[0]);
        } else {
            for (const auto& ip6Wide : adp.dns_ipv6) {
                std::string ip6 = wide_to_utf8(ip6Wide);
                if (ip6.empty()) {
                    continue;
                }
                std::string lower = ip6;
                std::transform(lower.begin(), lower.end(), lower.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                // Skip unscoped link-local fe80: and Windows fec0: site-local placeholder
                if (lower.rfind("fe80:", 0) == 0 && lower.find('%') == std::string::npos) {
                    continue;
                }
                if (lower.rfind("fec0:0:0:ffff::", 0) == 0) {
                    continue;
                }
                targetIp = std::move(ip6);
                break;
            }
        }

        if (!adp.is_dhcp_dns) {
            std::vector<DnsProfile> fallbackList;
            const std::vector<DnsProfile>* pList = &m_profiles;
            if (pList->empty() && m_configManager) {
                fallbackList = m_configManager->get_all_profiles();
                pList = &fallbackList;
            }

            std::string activeId = m_configManager ? m_configManager->get_active_profile_id() : std::string{};
            const DnsProfile* matchedProfile = nullptr;

            if (!adp.dns_ipv4.empty()) {
                std::string adPri = wide_to_utf8(adp.dns_ipv4[0]);
                std::string adSec = adp.dns_ipv4.size() > 1 ? wide_to_utf8(adp.dns_ipv4[1]) : "";

                // 1. Exact match (preferring activeId if multiple match)
                for (const auto& p : *pList) {
                    if (p.is_dhcp) continue;
                    if (p.primary_ipv4 == adPri) {
                        bool secMatches = (p.secondary_ipv4.empty() && adSec.empty()) ||
                                          (!p.secondary_ipv4.empty() && p.secondary_ipv4 == adSec);
                        if (secMatches) {
                            matchedProfile = &p;
                            if (p.id == activeId) break;
                        }
                    }
                }

                // 2. Primary IP match
                if (!matchedProfile) {
                    for (const auto& p : *pList) {
                        if (p.is_dhcp) continue;
                        if (p.primary_ipv4 == adPri) {
                            matchedProfile = &p;
                            if (p.id == activeId) break;
                        }
                    }
                }

                // 3. Any IP match in adapter.dns_ipv4 (including ip_pool)
                if (!matchedProfile) {
                    for (const auto& adIpWide : adp.dns_ipv4) {
                        std::string adIp = wide_to_utf8(adIpWide);
                        for (const auto& p : *pList) {
                            if (p.is_dhcp) continue;
                            bool inPool = (std::find(p.ip_pool.begin(), p.ip_pool.end(), adIp) != p.ip_pool.end());
                            if (p.primary_ipv4 == adIp || (!p.secondary_ipv4.empty() && p.secondary_ipv4 == adIp) || inPool) {
                                matchedProfile = &p;
                                if (p.id == activeId) break;
                            }
                        }
                        if (matchedProfile && matchedProfile->id == activeId) break;
                    }
                }
            } else if (!adp.dns_ipv6.empty()) {
                std::string adPri6 = wide_to_utf8(adp.dns_ipv6[0]);
                for (const auto& p : *pList) {
                    if (p.is_dhcp || p.primary_ipv6.empty()) continue;
                    if (p.primary_ipv6 == adPri6) {
                        matchedProfile = &p;
                        if (p.id == activeId) break;
                    }
                }
                if (!matchedProfile) {
                    for (const auto& adIpWide : adp.dns_ipv6) {
                        std::string adIp = wide_to_utf8(adIpWide);
                        for (const auto& p : *pList) {
                            if (p.is_dhcp) continue;
                            if ((!p.primary_ipv6.empty() && p.primary_ipv6 == adIp) ||
                                (!p.secondary_ipv6.empty() && p.secondary_ipv6 == adIp)) {
                                matchedProfile = &p;
                                if (p.id == activeId) break;
                            }
                        }
                        if (matchedProfile && matchedProfile->id == activeId) break;
                    }
                }
            }

            if (matchedProfile && !matchedProfile->doh_template.empty()) {
                targetDoh = matchedProfile->doh_template;
            }
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_pingMutex);
        if (targetIp == m_pingTargetIp && targetDoh == m_pingTargetDoh) return;
        std::lock_guard<std::mutex> historyLock(m_historyMutex);
        m_latencyHistory.clear();
        m_currentPingMs.store(-1, std::memory_order_release);
        m_pingTargetIp = std::move(targetIp);
        m_pingTargetDoh = std::move(targetDoh);
    }
    if (m_hGraphWnd) InvalidateRect(m_hGraphWnd, nullptr, FALSE);
}

void MainWindow::start_ping_worker() {
    m_stopPingWorker = false;
    m_pingWorker = std::thread([this]() {
        while (!m_stopPingWorker.load(std::memory_order_acquire)) {
            std::string ip_to_ping;
            std::string targetDoh;
            {
                std::lock_guard<std::mutex> lock(m_pingMutex);
                ip_to_ping = m_pingTargetIp;
                targetDoh = m_pingTargetDoh;
            }

            int ping_val = -1;
            if (!ip_to_ping.empty()) {
                ping_val = DnsBenchmark::ping_dns_server(ip_to_ping, 800, true);
            }
            if (ping_val < 0 && !targetDoh.empty() && !m_stopPingWorker.load(std::memory_order_acquire)) {
                ping_val = DnsBenchmark::ping_doh_server_domain(targetDoh, "google.com", 2000);
            }
            if (m_stopPingWorker.load(std::memory_order_acquire)) {
                break;
            }

            if (!ip_to_ping.empty() || !targetDoh.empty()) {
                std::lock_guard<std::mutex> targetLock(m_pingMutex);
                if (ip_to_ping != m_pingTargetIp || targetDoh != m_pingTargetDoh) continue;
                std::lock_guard<std::mutex> lock(m_historyMutex);
                m_currentPingMs.store(ping_val, std::memory_order_release);
                if (m_latencyHistory.size() >= 20) {
                    m_latencyHistory.erase(m_latencyHistory.begin());
                }
                m_latencyHistory.push_back(ping_val);
            }

            if (!m_isDestroying.load(std::memory_order_acquire) && m_hWnd && IsWindow(m_hWnd)) {
                PostMessageW(m_hWnd, WM_APP_PING_UPDATED, 0, 0);
            }

            // Optimal ping update interval: 3.0 seconds (30 * 100ms)
            // 20 historical points = 60 seconds history window
            for (int i = 0; i < 30 && !m_stopPingWorker.load(std::memory_order_acquire); ++i) {
                if (m_pingImmediate.exchange(false)) {
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    });
}

void MainWindow::stop_ping_worker() {
    m_stopPingWorker = true;
    m_pingImmediate = true;
    if (m_pingWorker.joinable()) {
        m_pingWorker.join();
    }
}

void MainWindow::trigger_immediate_ping() {
    m_pingImmediate = true;
}

void MainWindow::setup_tray_icon() {
    ZeroMemory(&m_nid, sizeof(m_nid));
    m_nid.cbSize = sizeof(NOTIFYICONDATAW);
    m_nid.hWnd = m_hWnd;
    m_nid.uID = 1;
    m_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    m_nid.uCallbackMessage = WM_APP_TRAYMSG;
    m_nid.hIcon = app_icon(m_hInstance, dark_icon(), m_dpi, 16);
    if (!m_nid.hIcon) m_nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    std::wstring trayTip = L"QuickDNS v" + std::wstring(quickdns::APP_VERSION_W) + L" — Быстрая смена DNS";
    wcsncpy_s(m_nid.szTip, trayTip.c_str(), _TRUNCATE);

    m_trayIconAdded = (Shell_NotifyIconW(NIM_ADD, &m_nid) != FALSE);
}

void MainWindow::remove_tray_icon() {
    if (m_trayIconAdded) {
        Shell_NotifyIconW(NIM_DELETE, &m_nid);
        m_trayIconAdded = false;
    }
}

void MainWindow::update_notification_button(bool initial) {
    if (!m_hBtnNotifications) return;
    const wchar_t* action = m_configManager->notifications_enabled()
        ? L"Выключить уведомления" : L"Включить уведомления";
    update_header_button(m_hBtnNotifications, action, initial);
}

void MainWindow::update_header_button(HWND button, const wchar_t* action, bool initial) {
    if (!button) return;
    SetWindowTextW(button, action);
    InvalidateRect(button, nullptr, FALSE);
    if (!m_hToolTip) return;
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = m_hWnd;
    ti.uId = reinterpret_cast<UINT_PTR>(button);
    ti.lpszText = const_cast<LPWSTR>(action);
    SendMessageW(m_hToolTip, initial ? TTM_ADDTOOLW : TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
}

void MainWindow::toggle_notifications() {
    const bool enabled = !m_configManager->notifications_enabled();
    m_configManager->set_notifications_enabled(enabled);
    update_notification_button(false);
    if (!enabled && m_trayIconAdded) {
        // An empty NIF_INFO dismisses a balloon already visible in the tray.
        auto clear = m_nid;
        clear.uFlags = NIF_INFO;
        Shell_NotifyIconW(NIM_MODIFY, &clear);
    }
    if (!m_configManager->save_to_file()) {
        MessageBoxW(get_modal_parent(), L"Не удалось сохранить настройку уведомлений. Изменение действует до закрытия QuickDNS.",
                    L"QuickDNS", MB_OK | MB_ICONWARNING);
    }
}

void MainWindow::show_tray_notification(const std::wstring& title, const std::wstring& message) {
    if (!m_trayIconAdded || !m_configManager->notifications_enabled()) return;
    auto notice = m_nid;
    notice.uFlags = NIF_INFO;
    wcsncpy_s(notice.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(notice.szInfo, message.c_str(), _TRUNCATE);
    notice.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &notice);
}

void MainWindow::restore_from_tray() {
    m_inTray = false;
    if (!IsWindowVisible(m_hWnd)) {
        ShowWindow(m_hWnd, SW_SHOW);
    } else if (IsIconic(m_hWnd)) {
        ShowWindow(m_hWnd, SW_RESTORE);
    }
    UpdateWindow(m_hWnd);

    HWND hPopup = GetLastActivePopup(m_hWnd);
    if (hPopup && hPopup != m_hWnd && IsWindow(hPopup)) {
        BringWindowToTop(hPopup);
        SetForegroundWindow(hPopup);
    } else {
        BringWindowToTop(m_hWnd);
        SetForegroundWindow(m_hWnd);
    }
}

void MainWindow::refresh_network_adapters() {
    std::wstring prevSelectedId;
    if (m_selectedAdapterIndex >= 0 && m_selectedAdapterIndex < static_cast<int>(m_adapters.size())) {
        prevSelectedId = m_adapters[m_selectedAdapterIndex].id;
    }

    m_adapters = m_dnsManager->get_network_adapters();
    ComboBox_ResetContent(m_hComboAdapter);

    int selectIndex = 0;
    for (size_t i = 0; i < m_adapters.size(); ++i) {
        const auto& adapter = m_adapters[i];
        std::wstring itemText = adapter.name + L" \u00B7 " + adapter.description;
        if (adapter.is_connected) {
            itemText += L" (подключено)";
        }
        ComboBox_AddString(m_hComboAdapter, itemText.c_str());

        if (!prevSelectedId.empty() && adapter.id == prevSelectedId) {
            selectIndex = static_cast<int>(i);
        }
    }

    if (!m_adapters.empty()) {
        m_selectedAdapterIndex = selectIndex;
        ComboBox_SetCurSel(m_hComboAdapter, m_selectedAdapterIndex);
    } else {
        m_selectedAdapterIndex = -1;
    }
    update_ping_target_ip();
}

void MainWindow::populate_profiles_combobox() {
    std::string prevSelectedId = m_configManager->get_active_profile_id();
    m_profiles = m_configManager->get_all_profiles();

    ComboBox_ResetContent(m_hComboProfile);

    int selectIndex = 0;
    for (size_t i = 0; i < m_profiles.size(); ++i) {
        const auto& p = m_profiles[i];
        std::wstring pName = utf8_to_wide(p.name);
        ComboBox_AddString(m_hComboProfile, pName.c_str());

        if (p.id == prevSelectedId) {
            selectIndex = static_cast<int>(i);
        }
    }

    if (!m_profiles.empty()) {
        m_selectedProfileIndex = selectIndex;
        ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
        on_profile_selected();
    }
}

void MainWindow::update_status_card() {
    std::wstring matchText;
    if (m_selectedAdapterIndex < 0 || m_selectedAdapterIndex >= static_cast<int>(m_adapters.size())) {
        set_static_text(m_hStatusAdapterName, L"Нет активного адаптера");
        set_static_text(m_hStatusDnsList, L"DNS: —");
        set_static_text(m_hStatusBadge, L"Сеть недоступна");
        set_static_text(m_hStatusMatch, L"");

        invalidate_status_node();
        return;
    }

    const auto& adapter = m_adapters[m_selectedAdapterIndex];
    std::wstring nameText = adapter.name + (adapter.is_connected ? L" \u00B7 Подключено" : L" \u00B7 Отключено");
    set_static_text(m_hStatusAdapterName, nameText.c_str());

    std::wstring dnsText = L"DNS: ";
    if (!adapter.dns_ipv4.empty()) {
        for (size_t i = 0; i < adapter.dns_ipv4.size(); ++i) {
            if (i > 0) dnsText += L", ";
            dnsText += adapter.dns_ipv4[i];
        }
    } else if (!adapter.dns_ipv6.empty()) {
        for (size_t i = 0; i < adapter.dns_ipv6.size(); ++i) {
            if (i > 0) dnsText += L", ";
            dnsText += adapter.dns_ipv6[i];
        }
    } else {
        dnsText += L"автоматически (DHCP)";
    }
    set_static_text(m_hStatusDnsList, dnsText.c_str());

    if (adapter.is_dhcp_dns) {
        set_static_text(m_hStatusBadge, L"Режим: автоматический (DHCP)");
    } else {
        std::wstring badge = L"Режим: пользовательский DNS";
        enum class MatchQuality { None, Partial, PrimaryOnly, Exact };
        MatchQuality bestQuality = MatchQuality::None;
        std::optional<DnsProfile> fallbackProfile;
        const DnsProfile* matchedProfile = nullptr;

        if (!adapter.dns_ipv4.empty()) {
            std::string adPri = wide_to_utf8(adapter.dns_ipv4[0]);
            std::string adSec = adapter.dns_ipv4.size() > 1 ? wide_to_utf8(adapter.dns_ipv4[1]) : "";

            // 1. Exact match (primary == adPri and secondary matches or is empty)
            for (const auto& p : m_profiles) {
                if (p.is_dhcp) continue;
                if (p.primary_ipv4 == adPri) {
                    bool secMatches = (p.secondary_ipv4.empty() && adSec.empty()) ||
                                      (!p.secondary_ipv4.empty() && p.secondary_ipv4 == adSec);
                    if (secMatches) {
                        matchedProfile = &p;
                        bestQuality = MatchQuality::Exact;
                        break;
                    }
                }
            }

            // 2. Primary matches adPri
            if (!matchedProfile) {
                for (const auto& p : m_profiles) {
                    if (p.is_dhcp) continue;
                    if (p.primary_ipv4 == adPri) {
                        matchedProfile = &p;
                        bestQuality = MatchQuality::PrimaryOnly;
                        break;
                    }
                }
            }

            // 3. Any IP match in adapter.dns_ipv4
            if (!matchedProfile) {
                for (const auto& adIpWide : adapter.dns_ipv4) {
                    std::string adIp = wide_to_utf8(adIpWide);
                    for (const auto& p : m_profiles) {
                        if (p.is_dhcp) continue;
                        if (p.primary_ipv4 == adIp || (!p.secondary_ipv4.empty() && p.secondary_ipv4 == adIp)) {
                            matchedProfile = &p;
                            bestQuality = MatchQuality::Partial;
                            break;
                        }
                    }
                    if (matchedProfile) break;
                }
            }

            // 4. Check active_profile_id from config as a fallback if any IP is associated
            if (!matchedProfile && m_configManager) {
                std::string activeId = m_configManager->get_active_profile_id();
                fallbackProfile = m_configManager->get_profile_by_id(activeId);
                if (fallbackProfile && !fallbackProfile->is_dhcp) {
                    for (const auto& adIpWide : adapter.dns_ipv4) {
                        std::string adIp = wide_to_utf8(adIpWide);
                        if ((!fallbackProfile->primary_ipv4.empty() && fallbackProfile->primary_ipv4 == adIp) ||
                            (!fallbackProfile->secondary_ipv4.empty() && fallbackProfile->secondary_ipv4 == adIp)) {
                            matchedProfile = &(*fallbackProfile);
                            bestQuality = MatchQuality::Partial;
                            break;
                        }
                    }
                }
            }
        } else if (!adapter.dns_ipv6.empty()) {
            std::string adPri6 = wide_to_utf8(adapter.dns_ipv6[0]);
            std::string adSec6 = adapter.dns_ipv6.size() > 1 ? wide_to_utf8(adapter.dns_ipv6[1]) : "";

            for (const auto& p : m_profiles) {
                if (p.is_dhcp || p.primary_ipv6.empty()) continue;
                if (p.primary_ipv6 == adPri6) {
                    bool secMatches = (p.secondary_ipv6.empty() && adSec6.empty()) ||
                                      (!p.secondary_ipv6.empty() && p.secondary_ipv6 == adSec6);
                    matchedProfile = &p;
                    bestQuality = secMatches ? MatchQuality::Exact : MatchQuality::PrimaryOnly;
                    break;
                }
            }

            if (!matchedProfile && m_configManager) {
                std::string activeId = m_configManager->get_active_profile_id();
                fallbackProfile = m_configManager->get_profile_by_id(activeId);
                if (fallbackProfile && !fallbackProfile->is_dhcp) {
                    for (const auto& adIpWide : adapter.dns_ipv6) {
                        std::string adIp = wide_to_utf8(adIpWide);
                        if ((!fallbackProfile->primary_ipv6.empty() && fallbackProfile->primary_ipv6 == adIp) ||
                            (!fallbackProfile->secondary_ipv6.empty() && fallbackProfile->secondary_ipv6 == adIp)) {
                            matchedProfile = &(*fallbackProfile);
                            bestQuality = MatchQuality::Partial;
                            break;
                        }
                    }
                }
            }
        }

        if (matchedProfile) {
            std::wstring pName = utf8_to_wide(matchedProfile->name);
            badge = L"Профиль: " + pName;
            if (bestQuality == MatchQuality::PrimaryOnly) {
                matchText = L"Совпадает только основной IP";
            } else if (bestQuality == MatchQuality::Partial) {
                matchText = L"Частичное совпадение адресов";
            } else {
                matchText = L"Адреса совпадают";
            }
        }
        set_static_text(m_hStatusBadge, badge.c_str());
    }
    set_static_text(m_hStatusMatch, matchText.c_str());

    invalidate_status_node();
    trigger_immediate_ping();
}

void MainWindow::auto_sync_profile_with_adapter() {
    if (m_selectedAdapterIndex < 0 || m_selectedAdapterIndex >= static_cast<int>(m_adapters.size())) {
        return;
    }

    const auto& adapter = m_adapters[m_selectedAdapterIndex];

    // 1. DHCP
    if (adapter.is_dhcp_dns || (adapter.dns_ipv4.empty() && adapter.dns_ipv6.empty())) {
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            if (m_profiles[i].is_dhcp) {
                m_selectedProfileIndex = static_cast<int>(i);
                ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
                on_profile_selected();
                return;
            }
        }
        return;
    }

    if (!adapter.dns_ipv4.empty()) {
        std::string adPri = wide_to_utf8(adapter.dns_ipv4[0]);
        std::string adSec = adapter.dns_ipv4.size() > 1 ? wide_to_utf8(adapter.dns_ipv4[1]) : "";

        // 2. Exact match (primary matches and secondary matches or is empty)
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            const auto& p = m_profiles[i];
            if (p.is_dhcp) continue;
            if (p.primary_ipv4 == adPri) {
                bool secMatches = (p.secondary_ipv4.empty() && adSec.empty()) ||
                                  (!p.secondary_ipv4.empty() && p.secondary_ipv4 == adSec);
                if (secMatches) {
                    m_selectedProfileIndex = static_cast<int>(i);
                    ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
                    on_profile_selected();
                    return;
                }
            }
        }

        // 3. Primary matches
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            const auto& p = m_profiles[i];
            if (p.is_dhcp) continue;
            if (p.primary_ipv4 == adPri) {
                m_selectedProfileIndex = static_cast<int>(i);
                ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
                on_profile_selected();
                return;
            }
        }

        // 4. Any IP match in adapter.dns_ipv4
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            const auto& p = m_profiles[i];
            if (p.is_dhcp) continue;
            for (const auto& adIpWide : adapter.dns_ipv4) {
                std::string adIp = wide_to_utf8(adIpWide);
                if (p.primary_ipv4 == adIp || (!p.secondary_ipv4.empty() && p.secondary_ipv4 == adIp)) {
                    m_selectedProfileIndex = static_cast<int>(i);
                    ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
                    on_profile_selected();
                    return;
                }
            }
        }
    } else if (!adapter.dns_ipv6.empty()) {
        std::string adPri6 = wide_to_utf8(adapter.dns_ipv6[0]);
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            const auto& p = m_profiles[i];
            if (p.is_dhcp || p.primary_ipv6.empty()) continue;
            if (p.primary_ipv6 == adPri6) {
                m_selectedProfileIndex = static_cast<int>(i);
                ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
                on_profile_selected();
                return;
            }
        }
    }

    // 5. Custom / Unlisted DNS: clear combobox selection and populate active adapter DNS
    m_selectedProfileIndex = -1;
    if (m_hComboProfile) {
        ComboBox_SetCurSel(m_hComboProfile, -1);
        InvalidateRect(m_hComboProfile, nullptr, FALSE);
    }
    if (m_hBtnDeleteProfile) {
        EnableWindow(m_hBtnDeleteProfile, FALSE);
    }
    if (m_hBtnIpPool) {
        EnableWindow(m_hBtnIpPool, FALSE);
    }

    std::wstring combinedIps;
    if (!adapter.dns_ipv4.empty()) {
        combinedIps = adapter.dns_ipv4[0];
        if (adapter.dns_ipv4.size() > 1 && !adapter.dns_ipv4[1].empty()) {
            combinedIps += L", " + adapter.dns_ipv4[1];
        }
    } else if (!adapter.dns_ipv6.empty()) {
        combinedIps = adapter.dns_ipv6[0];
        if (adapter.dns_ipv6.size() > 1 && !adapter.dns_ipv6[1].empty()) {
            combinedIps += L", " + adapter.dns_ipv6[1];
        }
    }
    if (m_hEditProfileIp) {
        SetWindowTextW(m_hEditProfileIp, combinedIps.c_str());
    }
    if (m_hEditProfileDoh) {
        SetWindowTextW(m_hEditProfileDoh, L"");
    }
    if (m_hProfileDetails) {
        set_static_text(m_hProfileDetails, L"На адаптере задан пользовательский DNS вне списка профилей");
    }
}

void MainWindow::check_manual_update() {
    if (m_isCheckingUpdate.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) return;
    if (m_isCheckingUpdate.exchange(true)) return;

    if (m_hBtnCheckUpdate) {
        EnableWindow(m_hBtnCheckUpdate, FALSE);
        SetWindowTextW(m_hBtnCheckUpdate, L"Проверка...");
    }

    HWND targetWnd = m_hWnd;
    m_tasks.run([this, targetWnd]() {
        auto optInfo = quickdns::AppUpdater::check_github_update(quickdns::APP_VERSION);
        if (m_isDestroying.load(std::memory_order_acquire)) {
            return;
        }
        auto* pResult = optInfo ? new quickdns::ReleaseInfo(*optInfo) : nullptr;
        if (m_isDestroying.load(std::memory_order_acquire) ||
            !PostMessageW(targetWnd, WM_APP_UPDATE_RESULT, 0, reinterpret_cast<LPARAM>(pResult))) {
            delete pResult;
        }
    });
}

void MainWindow::prompt_and_install_update(const quickdns::ReleaseInfo& info) {
    if (m_isDownloadingUpdate.load() || m_isBusy.load() || m_modalDepth > 0 || m_isDestroying.load()) {
        return;
    }

    std::wstring titleWide = utf8_to_wide(info.title);
    std::wstring verWide = utf8_to_wide(info.semver);
    std::wstring notesWide = utf8_to_wide(info.notes);

    std::wstring prompt = L"Доступна новая версия QuickDNS v" + verWide + L"\n\n"
                          L"Название: " + (titleWide.empty() ? (L"QuickDNS v" + verWide) : titleWide) + L"\n\n";

    if (!notesWide.empty()) {
        if (notesWide.length() > 500) {
            notesWide = notesWide.substr(0, 500) + L"...";
        }
        prompt += L"Что нового:\n" + notesWide + L"\n\n";
    }

    prompt += L"Скачать и установить обновление прямо сейчас?";

    int res = MessageBoxW(get_modal_parent(), prompt.c_str(), L"Доступно обновление QuickDNS", MB_YESNO | MB_ICONQUESTION);
    if (res != IDYES || m_isDestroying.load()) {
        return;
    }

    if (info.download_url.empty()) {
        MessageBoxW(get_modal_parent(), L"Не найден прямой файл обновления. Откройте страницу релиза на GitHub.",
                    L"Ошибка", MB_OK | MB_ICONERROR);
        ShellExecuteW(nullptr, L"open", L"https://github.com/szanko02/QuickDNS/releases/latest", nullptr, nullptr, SW_SHOW);
        return;
    }

    std::wstring currentExe;
    {
        std::vector<wchar_t> exeBuf(MAX_PATH);
        while (exeBuf.size() <= 32768) {
            DWORD exeLen = GetModuleFileNameW(nullptr, exeBuf.data(), static_cast<DWORD>(exeBuf.size()));
            if (exeLen == 0) {
                break;
            }
            if (exeLen < exeBuf.size() - 1) {
                currentExe.assign(exeBuf.data(), exeLen);
                break;
            }
            exeBuf.resize(exeBuf.size() * 2);
        }
    }
    if (currentExe.empty()) {
        MessageBoxW(get_modal_parent(), L"Не удалось определить путь к исполняемому файлу.", L"Ошибка обновления", MB_OK | MB_ICONERROR);
        return;
    }
    std::wstring exeDir = currentExe;
    size_t lastSlash = exeDir.find_last_of(L"\\/");
    if (lastSlash != std::wstring::npos) {
        exeDir = exeDir.substr(0, lastSlash + 1);
    } else {
        exeDir = L".\\";
    }

    std::wstring tempExe = exeDir + L"QuickDNS_update.exe";

    if (m_isDownloadingUpdate.exchange(true)) {
        return;
    }

    if (m_hBtnCheckUpdate) {
        EnableWindow(m_hBtnCheckUpdate, FALSE);
        SetWindowTextW(m_hBtnCheckUpdate, L"Скачивание...");
    }

    HWND targetWnd = m_hWnd;
    bool inTray = m_inTray;
    bool noElevate = has_no_elevate_arg();
    std::wstring dlUrl = utf8_to_wide(info.download_url);
    std::wstring sha256Url = utf8_to_wide(info.sha256_url);

    m_tasks.run([this, targetWnd, dlUrl, sha256Url, tempExe, inTray, noElevate]() {
        auto postDownloadResult = [this, targetWnd](quickdns::DownloadUpdateResult* pOut) {
            if (m_isDestroying.load(std::memory_order_acquire) ||
                !PostMessageW(targetWnd, WM_APP_DOWNLOAD_RESULT, 0, reinterpret_cast<LPARAM>(pOut))) {
                m_isDownloadingUpdate = false;
                delete pOut;
            }
        };

        auto* res = new quickdns::DownloadUpdateResult();
        if (sha256Url.empty()) {
            res->success = false;
            res->errorMessage = L"Контрольная сумма SHA-256 релиза не найдена на GitHub. Установка отменена в целях безопасности.";
            res->errorTitle = L"Ошибка безопасности";
            postDownloadResult(res);
            return;
        }

        std::string expectedSha256 = quickdns::AppUpdater::download_sha256(sha256Url);
        if (expectedSha256.length() != 64) {
            res->success = false;
            res->errorMessage = L"Не удалось загрузить контрольную сумму SHA-256. Установка отменена в целях безопасности.";
            res->errorTitle = L"Ошибка безопасности";
            postDownloadResult(res);
            return;
        }

        bool ok = quickdns::AppUpdater::download_file(dlUrl, tempExe, nullptr);
        if (ok) {
            bool verified = quickdns::AppUpdater::verify_downloaded_executable(tempExe, expectedSha256);
            if (!verified) {
                DeleteFileW(tempExe.c_str());
                res->success = false;
                res->errorMessage = L"Целостность файла обновления не подтверждена (неверный SHA-256 или поврежденный файл). Установка отменена.";
                res->errorTitle = L"Ошибка проверки целостности";
            } else {
                std::wstring updaterError;
                bool restarted = quickdns::AppUpdater::apply_update_and_restart(tempExe, &updaterError, inTray, noElevate);
                if (!restarted) {
                    DeleteFileW(tempExe.c_str());
                    res->success = false;
                    res->errorMessage = L"Не удалось применить обновление автоматически.";
                    if (!updaterError.empty()) {
                        res->errorMessage += L"\n" + updaterError;
                    }
                    res->errorTitle = L"Ошибка обновления";
                } else {
                    res->success = true;
                }
            }
        } else {
            DeleteFileW(tempExe.c_str());
            res->success = false;
            res->errorMessage = L"Не удалось скачать файл обновления. Повторите попытку позже.";
            res->errorTitle = L"Ошибка скачивания";
        }

        postDownloadResult(res);
    });
}

void MainWindow::on_adapter_changed() {
    m_selectedAdapterIndex = ComboBox_GetCurSel(m_hComboAdapter);
    update_ping_target_ip();
    auto_sync_profile_with_adapter();
    update_status_card();

    if (m_hBtnWinNetwork && m_selectedAdapterIndex >= 0 && m_selectedAdapterIndex < static_cast<int>(m_adapters.size())) {
        const auto& adapter = m_adapters[m_selectedAdapterIndex];
        auto toLowerWide = [](std::wstring s) {
            std::transform(s.begin(), s.end(), s.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c))); });
            return s;
        };
        std::wstring nameLower = toLowerWide(adapter.name);
        std::wstring descLower = toLowerWide(adapter.description);

        if (nameLower.find(L"wi-fi") != std::wstring::npos || 
            nameLower.find(L"wifi") != std::wstring::npos ||
            nameLower.find(L"беспровод") != std::wstring::npos ||
            descLower.find(L"wireless") != std::wstring::npos ||
            descLower.find(L"wi-fi") != std::wstring::npos) {
            SetWindowTextW(m_hBtnWinNetwork, L"Параметры Wi-Fi");
        } else {
            SetWindowTextW(m_hBtnWinNetwork, L"Параметры Ethernet");
        }
    }
}

void MainWindow::on_profile_selected() {
    m_selectedProfileIndex = ComboBox_GetCurSel(m_hComboProfile);
    if (m_selectedProfileIndex >= 0 && m_selectedProfileIndex < static_cast<int>(m_profiles.size())) {
        const auto& p = m_profiles[m_selectedProfileIndex];
        std::wstring ipText;
        std::wstring dohText;
        std::wstring descText;

        if (p.is_dhcp) {
            ipText = L"Автоматически (DHCP)";
            dohText = L"";
            descText = L"Автоматическое получение DNS-серверов от роутера или провайдера";
        } else {
            std::wstring pri  = utf8_to_wide(p.primary_ipv4);
            std::wstring sec  = utf8_to_wide(p.secondary_ipv4);
            std::wstring pri6 = utf8_to_wide(p.primary_ipv6);
            std::wstring sec6 = utf8_to_wide(p.secondary_ipv6);
            descText = utf8_to_wide(p.description);
            while (!descText.empty() && descText.back() == L'.') {
                descText.pop_back();
            }
            if (p.is_smart_dns && !p.unblocked_summary.empty()) {
                descText += L" \u00B7 Доступ: " + utf8_to_wide(p.unblocked_summary);
            }
            dohText = utf8_to_wide(p.doh_template);
            ipText = pri;
            if (!sec.empty()) ipText += (ipText.empty() ? L"" : L", ") + sec;
            if (!pri6.empty()) ipText += (ipText.empty() ? L"" : L", ") + pri6;
            if (!sec6.empty()) ipText += (ipText.empty() ? L"" : L", ") + sec6;
        }

        if (m_hEditProfileIp) {
            SetWindowTextW(m_hEditProfileIp, ipText.c_str());
        }
        if (m_hEditProfileDoh) {
            SetWindowTextW(m_hEditProfileDoh, dohText.c_str());
        }
        if (m_hProfileDetails) {
            set_static_text(m_hProfileDetails, descText.c_str());
        }

        if (m_hBtnDeleteProfile) {
            EnableWindow(m_hBtnDeleteProfile, !p.is_builtin);
        }
        if (m_hBtnIpPool) {
            EnableWindow(m_hBtnIpPool, !p.is_dhcp && !m_isVerifyingSmartDns.load());
        }
    }
}

void MainWindow::apply_selected_dns() {
    if (m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) return;
    if (m_selectedAdapterIndex < 0 || m_selectedAdapterIndex >= static_cast<int>(m_adapters.size())) {
        MessageBoxW(get_modal_parent(), L"Выберите сетевой адаптер для применения DNS.", L"Предупреждение", MB_OK | MB_ICONWARNING);
        return;
    }
    if (m_selectedProfileIndex < 0 || m_selectedProfileIndex >= static_cast<int>(m_profiles.size())) {
        MessageBoxW(get_modal_parent(), L"Выберите профиль DNS.", L"Предупреждение", MB_OK | MB_ICONWARNING);
        return;
    }

    {
        const DnsProfile& selectedProfile = m_profiles[m_selectedProfileIndex];
        const bool isDohOnlyProfile =
            selectedProfile.id == "dns_ai" ||
            selectedProfile.id == "magicdns" ||
            selectedProfile.id == "lunemi" ||
            selectedProfile.id == "zapret" ||
            (!selectedProfile.doh_template.empty() &&
             selectedProfile.unblocked_summary.find("только DoH") != std::string::npos);

        if (isDohOnlyProfile && is_windows_build_below_22000()) {
            ModalDepthGuard modalGuard(this);
            const std::wstring profileNameW = utf8_to_wide(selectedProfile.name);
            const std::wstring dohUrlW = utf8_to_wide(selectedProfile.doh_template);
            std::wstring warnText =
                L"Профиль «" + profileNameW +
                L"» не использует незашифрованный DNS на порту 53 "
                L"и работает только через защищенный протокол DoH (DNS-over-HTTPS).\n\n"
                L"В Windows 10 нет встроенной системной поддержки DoH (она доступна только начиная с Windows 11). "
                L"Применение этого профиля на уровне сетевого адаптера в Windows 10 приведет к потере разрешения имен сайтов в системе.\n\n";
            if (!dohUrlW.empty()) {
                warnText +=
                    L"На Windows 10 рекомендуется отменить установку в систему и прописать DoH вручную внутри браузера "
                    L"(Chrome, Edge или Firefox -> Безопасный DNS):\n" +
                    dohUrlW + L"\n\n";
            }
            warnText += L"Все равно применить профиль «" + profileNameW + L"» к сетевому адаптеру?";
            UINT mbFlags = MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | (m_inTray ? MB_SETFOREGROUND : 0);
            int choice = MessageBoxW(get_modal_parent(), warnText.c_str(), L"Предупреждение для Windows 10", mbFlags);
            if (choice != IDYES || m_isDestroying.load() || m_isBusy.load() || m_isDownloadingUpdate.load()) {
                return;
            }
            if (m_selectedAdapterIndex < 0 || m_selectedAdapterIndex >= static_cast<int>(m_adapters.size()) ||
                m_selectedProfileIndex < 0 || m_selectedProfileIndex >= static_cast<int>(m_profiles.size())) {
                return;
            }
        }
    }

    m_isBusy = true;
    EnableWindow(m_hBtnApply, FALSE);
    EnableWindow(m_hBtnBenchmark, FALSE);
    if (m_hBtnSmartDnsCatalog) EnableWindow(m_hBtnSmartDnsCatalog, FALSE);
    if (m_hBtnAiCheck) EnableWindow(m_hBtnAiCheck, FALSE);
    EnableWindow(m_hBtnResetDhcp, FALSE);
    EnableWindow(m_hBtnFlushDns, FALSE);
    if (m_hBtnWinNetwork) EnableWindow(m_hBtnWinNetwork, FALSE);

    NetworkAdapterInfo adapter = m_adapters[m_selectedAdapterIndex];
    DnsProfile profile = m_profiles[m_selectedProfileIndex];
    HWND targetWnd = m_hWnd;

    // Read manual / custom DoH template from edit control if specified
    std::wstring manualDoh;
    if (m_hEditProfileDoh) {
        wchar_t buf[512] = {0};
        GetWindowTextW(m_hEditProfileDoh, buf, 512);
        manualDoh = buf;
        while (!manualDoh.empty() && (manualDoh.back() == L' ' || manualDoh.back() == L'\r' || manualDoh.back() == L'\n' || manualDoh.back() == L'\t')) {
            manualDoh.pop_back();
        }
        while (!manualDoh.empty() && (manualDoh.front() == L' ' || manualDoh.front() == L'\t')) {
            manualDoh.erase(0, 1);
        }
    }

    DnsManager* dnsMgr = m_dnsManager.get();

    m_tasks.run([this, dnsMgr, adapter, profile, manualDoh, targetWnd]() {
        auto* res = new quickdns::DnsApplyResult();
        res->is_dhcp = profile.is_dhcp;
        res->profile_id = profile.id;
        res->profile_name = utf8_to_wide(profile.name);

        if (profile.is_dhcp) {
            res->success = dnsMgr->reset_to_dhcp(adapter);
            res->message = res->success ? L"Сетевой адаптер успешно переключен на DHCP." 
                                        : L"Не удалось сбросить DNS на DHCP: " + dnsMgr->get_last_error();
        } else {
            std::wstring pri_v4 = utf8_to_wide(profile.primary_ipv4);
            std::wstring sec_v4 = utf8_to_wide(profile.secondary_ipv4);
            std::wstring pri_v6 = utf8_to_wide(profile.primary_ipv6);
            std::wstring sec_v6 = utf8_to_wide(profile.secondary_ipv6);
            std::wstring doh = manualDoh.empty() ? utf8_to_wide(profile.doh_template) : manualDoh;

            res->success = dnsMgr->set_static_dns(adapter, pri_v4, sec_v4, pri_v6, sec_v6, doh);
            res->message = res->success ? L"DNS-серверы применены"
                                        : L"Не удалось применить DNS: " + dnsMgr->get_last_error();

            bool adapterHasIpv6 = adapter.has_ipv6 || !adapter.dns_ipv6.empty();
            bool profileHasIpv6 = !profile.primary_ipv6.empty() || !profile.secondary_ipv6.empty();
            if (res->success && adapterHasIpv6 && !profileHasIpv6) {
                res->ipv6_warning = true;
            }
        }

        if (m_isDestroying.load(std::memory_order_acquire) ||
            !PostMessageW(targetWnd, WM_APP_DNS_APPLIED, 0, reinterpret_cast<LPARAM>(res))) {
            delete res;
        }
    });
}

void MainWindow::reset_to_dhcp() {
    if (m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) return;
    if (m_selectedAdapterIndex < 0 || m_selectedAdapterIndex >= static_cast<int>(m_adapters.size())) {
        return;
    }

    m_isBusy = true;
    EnableWindow(m_hBtnApply, FALSE);
    EnableWindow(m_hBtnBenchmark, FALSE);
    if (m_hBtnSmartDnsCatalog) EnableWindow(m_hBtnSmartDnsCatalog, FALSE);
    if (m_hBtnAiCheck) EnableWindow(m_hBtnAiCheck, FALSE);
    EnableWindow(m_hBtnResetDhcp, FALSE);
    EnableWindow(m_hBtnFlushDns, FALSE);
    if (m_hBtnWinNetwork) EnableWindow(m_hBtnWinNetwork, FALSE);

    NetworkAdapterInfo adapter = m_adapters[m_selectedAdapterIndex];
    HWND targetWnd = m_hWnd;
    DnsManager* dnsMgr = m_dnsManager.get();

    m_tasks.run([this, dnsMgr, adapter, targetWnd]() {
        auto* res = new quickdns::DnsApplyResult();
        res->is_dhcp = true;
        res->profile_id = "dhcp";
        res->profile_name = L"DHCP";
        res->success = dnsMgr->reset_to_dhcp(adapter);
        if (!res->success) {
            res->message = L"Не удалось сбросить DNS: " + dnsMgr->get_last_error();
        }

        if (m_isDestroying.load(std::memory_order_acquire) ||
            !PostMessageW(targetWnd, WM_APP_DNS_APPLIED, 0, reinterpret_cast<LPARAM>(res))) {
            delete res;
        }
    });
}

void MainWindow::flush_dns_cache() {
    if (m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) return;
    bool ok = m_dnsManager->flush_dns_cache();
    if (ok) {
        if (!m_configManager->notifications_enabled()) return;
        show_tray_notification(L"Очистка кэша", L"Кэш сопоставителя DNS Windows очищен");
        MessageBoxW(get_modal_parent(), L"Кэш DNS очищен", L"Очистка кэша", MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(get_modal_parent(), L"Не удалось сбросить DNS-кэш", L"Предупреждение", MB_OK | MB_ICONWARNING);
    }
}

void MainWindow::open_add_profile_dialog() {
    if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) {
        return;
    }

    std::wstring prefillPri;
    std::wstring prefillSec;
    if (m_selectedAdapterIndex >= 0 && m_selectedAdapterIndex < static_cast<int>(m_adapters.size())) {
        const auto& adapter = m_adapters[m_selectedAdapterIndex];
        if (!adapter.is_dhcp_dns && !adapter.dns_ipv4.empty()) {
            prefillPri = adapter.dns_ipv4[0];
            if (adapter.dns_ipv4.size() > 1) {
                prefillSec = adapter.dns_ipv4[1];
            }
        }
    }

    std::optional<DnsProfile> newProfile;
    {
        ModalDepthGuard modalGuard(this);
        newProfile = AddProfileDialog::show(m_hWnd, m_hInstance, m_isDarkMode, m_uiStyle, prefillPri, prefillSec);
    }
    if (!m_hWnd || !IsWindow(m_hWnd) || m_isDestroying.load()) {
        return;
    }
    if (newProfile.has_value()) {
        m_configManager->add_profile(newProfile.value());
        m_configManager->set_active_profile_id(newProfile.value().id);
        m_configManager->save_to_file();
        populate_profiles_combobox();
        update_status_card();
        show_tray_notification(L"Профиль добавлен", L"Пользовательский профиль успешно сохранен.");
    }
}

void MainWindow::open_benchmark_dialog() {
    if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) {
        return;
    }

    std::optional<std::string> selectedId;
    {
        ModalDepthGuard modalGuard(this);
        selectedId = BenchmarkDialog::show(m_hWnd, m_hInstance, m_profiles, m_configManager->get_active_profile_id(), m_isDarkMode, m_uiStyle);
    }
    if (!m_hWnd || !IsWindow(m_hWnd) || m_isDestroying.load()) {
        return;
    }
    if (selectedId.has_value()) {
        std::string chosenId = selectedId.value();
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            if (m_profiles[i].id == chosenId) {
                m_selectedProfileIndex = static_cast<int>(i);
                ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
                on_profile_selected();
                apply_selected_dns();
                break;
            }
        }
    }
}

void MainWindow::open_smartdns_catalog_dialog() {
    if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) {
        return;
    }

    std::optional<std::string> selectedId;
    {
        ModalDepthGuard modalGuard(this);
        selectedId = SmartDnsDialog::show(m_hWnd, m_hInstance, m_profiles, m_configManager->get_active_profile_id(), m_isDarkMode, m_uiStyle, m_configManager.get());
    }
    if (!m_hWnd || !IsWindow(m_hWnd) || m_isDestroying.load()) {
        return;
    }
    m_profiles = m_configManager->get_all_profiles();
    populate_profiles_combobox();
    if (selectedId.has_value()) {
        std::string chosenId = selectedId.value();
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            if (m_profiles[i].id == chosenId) {
                m_selectedProfileIndex = static_cast<int>(i);
                ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
                on_profile_selected();
                apply_selected_dns();
                break;
            }
        }
    } else {
        if (m_selectedProfileIndex >= 0 && m_selectedProfileIndex < static_cast<int>(m_profiles.size())) {
            on_profile_selected();
        }
        update_status_card();
    }
}

void MainWindow::open_ai_check_dialog() {
    if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) {
        return;
    }

    std::optional<std::string> selectedId;
    {
        ModalDepthGuard modalGuard(this);
        selectedId = quickdns::AiCheckDialog::show(
            m_hWnd,
            m_hInstance,
            m_profiles,
            m_configManager->get_active_profile_id(),
            m_isDarkMode,
            m_uiStyle
        );
    }
    if (!m_hWnd || !IsWindow(m_hWnd) || m_isDestroying.load()) {
        return;
    }
    if (selectedId.has_value()) {
        std::string chosenId = selectedId.value();
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            if (m_profiles[i].id == chosenId) {
                m_selectedProfileIndex = static_cast<int>(i);
                ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
                on_profile_selected();
                apply_selected_dns();
                break;
            }
        }
    }
}

void MainWindow::open_windows_network_settings() {
    if (m_isDestroying.load()) return;

    // Determine the precise settings page based on active adapter type
    std::wstring targetUri = L"ms-settings:network-ethernet";

    if (m_selectedAdapterIndex >= 0 && m_selectedAdapterIndex < static_cast<int>(m_adapters.size())) {
        const auto& adapter = m_adapters[m_selectedAdapterIndex];
        auto toLowerWide = [](std::wstring s) {
            std::transform(s.begin(), s.end(), s.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c))); });
            return s;
        };
        std::wstring nameLower = toLowerWide(adapter.name);
        std::wstring descLower = toLowerWide(adapter.description);

        if (nameLower.find(L"wi-fi") != std::wstring::npos || 
            nameLower.find(L"wifi") != std::wstring::npos ||
            nameLower.find(L"беспровод") != std::wstring::npos ||
            descLower.find(L"wireless") != std::wstring::npos ||
            descLower.find(L"wi-fi") != std::wstring::npos) {
            targetUri = L"ms-settings:network-wifi";
        }
    }

    // 1. Open Windows 11 Modern Settings directly to Ethernet or Wi-Fi settings
    HINSTANCE res = ShellExecuteW(m_hWnd, L"open", targetUri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(res) <= 32) {
        // Fallback 1: general network settings page
        HINSTANCE resNet = ShellExecuteW(m_hWnd, L"open", L"ms-settings:network", nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(resNet) <= 32) {
            // Fallback 2: classic Network Connections control panel
            ShellExecuteW(m_hWnd, L"open", L"control.exe", L"ncpa.cpl", nullptr, SW_SHOWNORMAL);
            return;
        }
    }

    // 2. Automatically click the "Изменить" (Edit) DNS button in Settings via UI Automation
    m_tasks.run([this]() {
        if (m_tasks.is_stopping() || m_isDestroying.load(std::memory_order_acquire)) {
            return;
        }

        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(hr)) return;

        IUIAutomation* pAutomation = nullptr;
        hr = CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation, reinterpret_cast<void**>(&pAutomation));
        if (SUCCEEDED(hr) && pAutomation) {
            IUIAutomationElement* pRoot = nullptr;
            if (SUCCEEDED(pAutomation->GetRootElement(&pRoot)) && pRoot) {
                IUIAutomationCondition* pTrueCond = nullptr;
                if (SUCCEEDED(pAutomation->CreateTrueCondition(&pTrueCond)) && pTrueCond) {
                    // Poll up to ~4 seconds (16 * 5 * 50ms) while checking stop flag every 50ms
                    for (int attempt = 0; attempt < 16 && !m_tasks.is_stopping() && !m_isDestroying.load(std::memory_order_acquire); ++attempt) {
                        for (int step = 0; step < 5; ++step) {
                            if (m_tasks.is_stopping() || m_isDestroying.load(std::memory_order_acquire)) {
                                break;
                            }
                            Sleep(50);
                        }
                        if (m_tasks.is_stopping() || m_isDestroying.load(std::memory_order_acquire)) {
                            break;
                        }

                        IUIAutomationElementArray* pWindows = nullptr;
                        if (SUCCEEDED(pRoot->FindAll(TreeScope_Children, pTrueCond, &pWindows)) && pWindows) {
                            int winCount = 0;
                            pWindows->get_Length(&winCount);

                            bool clicked = false;
                            for (int w = 0; w < winCount && !clicked && !m_tasks.is_stopping(); ++w) {
                                IUIAutomationElement* pWin = nullptr;
                                pWindows->GetElement(w, &pWin);
                                if (!pWin) continue;

                                BSTR bCls = nullptr;
                                BSTR bTitle = nullptr;
                                pWin->get_CurrentClassName(&bCls);
                                pWin->get_CurrentName(&bTitle);
                                std::wstring cls = bCls ? bCls : L"";
                                std::wstring title = bTitle ? bTitle : L"";
                                if (bCls) SysFreeString(bCls);
                                if (bTitle) SysFreeString(bTitle);

                                if (cls == L"ApplicationFrameWindow" || title.find(L"Настройки") != std::wstring::npos || title.find(L"Settings") != std::wstring::npos) {
                                    IUIAutomationTreeWalker* pWalker = nullptr;
                                    pAutomation->get_ControlViewWalker(&pWalker);

                                    auto to_lower_str = [](const std::wstring& str) {
                                        std::wstring out = str;
                                        for (auto& c : out) {
                                            if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
                                            if (c >= L'А' && c <= L'Я') c = static_cast<wchar_t>(c + (L'а' - L'А'));
                                            if (c == L'Ё') c = L'ё';
                                        }
                                        return out;
                                    };

                                    // Strategy 1: Find the specific DNS setting card / header text ("Назначение DNS-сервера" / "DNS server assignment")
                                    VARIANT varText;
                                    varText.vt = VT_I4;
                                    varText.lVal = UIA_TextControlTypeId;
                                    IUIAutomationCondition* pTextCond = nullptr;
                                    if (SUCCEEDED(pAutomation->CreatePropertyCondition(UIA_ControlTypePropertyId, varText, &pTextCond)) && pTextCond) {
                                        IUIAutomationElementArray* pTexts = nullptr;
                                        if (SUCCEEDED(pWin->FindAll(TreeScope_Descendants, pTextCond, &pTexts)) && pTexts) {
                                            int tCount = 0;
                                            pTexts->get_Length(&tCount);
                                            for (int t = 0; t < tCount && !clicked; ++t) {
                                                IUIAutomationElement* pText = nullptr;
                                                pTexts->GetElement(t, &pText);
                                                if (!pText) continue;

                                                BSTR bTxt = nullptr;
                                                pText->get_CurrentName(&bTxt);
                                                std::wstring txt = bTxt ? to_lower_str(bTxt) : L"";
                                                if (bTxt) SysFreeString(bTxt);

                                                if (txt.find(L"dns") != std::wstring::npos && 
                                                    txt.find(L"auth") == std::wstring::npos && 
                                                    txt.find(L"подлинност") == std::wstring::npos) {

                                                    // Walk up to find the enclosing SettingCard / container
                                                    if (pWalker) {
                                                        IUIAutomationElement* pCard = pText;
                                                        pCard->AddRef();
                                                        for (int depth = 0; depth < 3 && !clicked; ++depth) {
                                                            IUIAutomationElement* pParent = nullptr;
                                                            if (SUCCEEDED(pWalker->GetParentElement(pCard, &pParent)) && pParent) {
                                                                VARIANT varBtn;
                                                                varBtn.vt = VT_I4;
                                                                varBtn.lVal = UIA_ButtonControlTypeId;
                                                                IUIAutomationCondition* pBtnCond = nullptr;
                                                                if (SUCCEEDED(pAutomation->CreatePropertyCondition(UIA_ControlTypePropertyId, varBtn, &pBtnCond)) && pBtnCond) {
                                                                    IUIAutomationElementArray* pCardButtons = nullptr;
                                                                    if (SUCCEEDED(pParent->FindAll(TreeScope_Descendants, pBtnCond, &pCardButtons)) && pCardButtons) {
                                                                        int bLen = 0;
                                                                        pCardButtons->get_Length(&bLen);
                                                                        for (int b = 0; b < bLen; ++b) {
                                                                            IUIAutomationElement* pBtn = nullptr;
                                                                            pCardButtons->GetElement(b, &pBtn);
                                                                            if (!pBtn) continue;

                                                                            BSTR bName = nullptr;
                                                                            BSTR bId = nullptr;
                                                                            pBtn->get_CurrentName(&bName);
                                                                            pBtn->get_CurrentAutomationId(&bId);
                                                                            std::wstring bname = bName ? to_lower_str(bName) : L"";
                                                                            std::wstring bid = bId ? to_lower_str(bId) : L"";
                                                                            if (bName) SysFreeString(bName);
                                                                            if (bId) SysFreeString(bId);

                                                                            if (bname.find(L"auth") == std::wstring::npos && 
                                                                                bname.find(L"подлинност") == std::wstring::npos &&
                                                                                bname != L"редактировать" &&
                                                                                bid.find(L"ip") == std::wstring::npos) {
                                                                                IUIAutomationInvokePattern* pInvoke = nullptr;
                                                                                if (SUCCEEDED(pBtn->GetCurrentPatternAs(UIA_InvokePatternId, IID_IUIAutomationInvokePattern, reinterpret_cast<void**>(&pInvoke))) && pInvoke) {
                                                                                    pInvoke->Invoke();
                                                                                    pInvoke->Release();
                                                                                    clicked = true;
                                                                                    pBtn->Release();
                                                                                    break;
                                                                                }
                                                                            }
                                                                            pBtn->Release();
                                                                        }
                                                                        pCardButtons->Release();
                                                                    }
                                                                    pBtnCond->Release();
                                                                }
                                                                pCard->Release();
                                                                pCard = pParent;
                                                            } else {
                                                                pCard->Release();
                                                                break;
                                                            }
                                                        }
                                                    }
                                                }
                                                pText->Release();
                                            }
                                            pTexts->Release();
                                        }
                                        pTextCond->Release();
                                    }

                                    // Strategy 2: If Strategy 1 didn't trigger, inspect all buttons with strict DNS validation
                                    if (!clicked) {
                                        VARIANT varBtn;
                                        varBtn.vt = VT_I4;
                                        varBtn.lVal = UIA_ButtonControlTypeId;
                                        IUIAutomationCondition* pBtnCond = nullptr;
                                        if (SUCCEEDED(pAutomation->CreatePropertyCondition(UIA_ControlTypePropertyId, varBtn, &pBtnCond)) && pBtnCond) {
                                            IUIAutomationElementArray* pButtons = nullptr;
                                            if (SUCCEEDED(pWin->FindAll(TreeScope_Descendants, pBtnCond, &pButtons)) && pButtons) {
                                                int btnCount = 0;
                                                pButtons->get_Length(&btnCount);

                                                for (int b = 0; b < btnCount && !clicked; ++b) {
                                                    IUIAutomationElement* pButton = nullptr;
                                                    pButtons->GetElement(b, &pButton);
                                                    if (!pButton) continue;

                                                    BSTR bBtnName = nullptr;
                                                    BSTR bAutoId = nullptr;
                                                    BSTR bHelp = nullptr;
                                                    pButton->get_CurrentName(&bBtnName);
                                                    pButton->get_CurrentAutomationId(&bAutoId);
                                                    pButton->get_CurrentHelpText(&bHelp);
                                                    std::wstring btnName = bBtnName ? to_lower_str(bBtnName) : L"";
                                                    std::wstring btnAutoId = bAutoId ? to_lower_str(bAutoId) : L"";
                                                    std::wstring btnHelp = bHelp ? to_lower_str(bHelp) : L"";
                                                    if (bBtnName) SysFreeString(bBtnName);
                                                    if (bAutoId) SysFreeString(bAutoId);
                                                    if (bHelp) SysFreeString(bHelp);

                                                    bool isReject = (btnName.find(L"подлинност") != std::wstring::npos ||
                                                                     btnName.find(L"auth") != std::wstring::npos ||
                                                                     btnAutoId.find(L"auth") != std::wstring::npos ||
                                                                     btnAutoId.find(L"802") != std::wstring::npos ||
                                                                     btnAutoId.find(L"eap") != std::wstring::npos ||
                                                                     btnName == L"редактировать" ||
                                                                     btnName.find(L"ip") != std::wstring::npos ||
                                                                     btnAutoId.find(L"ip") != std::wstring::npos);

                                                    if (!isReject) {
                                                        bool isDns = false;
                                                        if (btnAutoId.find(L"dns") != std::wstring::npos ||
                                                            btnName.find(L"dns") != std::wstring::npos ||
                                                            btnHelp.find(L"dns") != std::wstring::npos) {
                                                            isDns = true;
                                                        } else if (pWalker && (btnName == L"изменить" || btnName == L"edit")) {
                                                            IUIAutomationElement* pCurr = pButton;
                                                            pCurr->AddRef();
                                                            for (int depth = 0; depth < 5 && !isDns && !isReject; ++depth) {
                                                                IUIAutomationElement* pParent = nullptr;
                                                                if (SUCCEEDED(pWalker->GetParentElement(pCurr, &pParent)) && pParent) {
                                                                    BSTR pName = nullptr;
                                                                    BSTR pId = nullptr;
                                                                    pParent->get_CurrentName(&pName);
                                                                    pParent->get_CurrentAutomationId(&pId);
                                                                    std::wstring pn = pName ? to_lower_str(pName) : L"";
                                                                    std::wstring pi = pId ? to_lower_str(pId) : L"";
                                                                    if (pName) SysFreeString(pName);
                                                                    if (pId) SysFreeString(pId);

                                                                    if (pn.find(L"подлинност") != std::wstring::npos ||
                                                                        pn.find(L"auth") != std::wstring::npos ||
                                                                        pi.find(L"auth") != std::wstring::npos) {
                                                                        isReject = true;
                                                                    } else if (pn.find(L"dns") != std::wstring::npos || pi.find(L"dns") != std::wstring::npos) {
                                                                        isDns = true;
                                                                    }
                                                                    pCurr->Release();
                                                                    pCurr = pParent;
                                                                } else {
                                                                    pCurr->Release();
                                                                    break;
                                                                }
                                                            }
                                                        }

                                                        if (!isReject && isDns) {
                                                            IUIAutomationInvokePattern* pInvoke = nullptr;
                                                            if (SUCCEEDED(pButton->GetCurrentPatternAs(UIA_InvokePatternId, IID_IUIAutomationInvokePattern, reinterpret_cast<void**>(&pInvoke))) && pInvoke) {
                                                                pInvoke->Invoke();
                                                                pInvoke->Release();
                                                                clicked = true;
                                                                pButton->Release();
                                                                break;
                                                            }
                                                        }
                                                    }
                                                    pButton->Release();
                                                }
                                                pButtons->Release();
                                            }
                                            pBtnCond->Release();
                                        }
                                    }

                                    if (pWalker) pWalker->Release();
                                }
                                pWin->Release();
                                if (clicked) break;
                            }
                            pWindows->Release();
                            if (clicked) {
                                break;
                            }
                        }
                    }
                    pTrueCond->Release();
                }
                pRoot->Release();
            }
            pAutomation->Release();
        }
        CoUninitialize();
    });
}

void MainWindow::copy_text_to_clipboard(const std::wstring& text) {
    if (text.empty()) return;
    if (!OpenClipboard(m_hWnd)) return;
    EmptyClipboard();

    size_t bytes = (text.length() + 1) * sizeof(wchar_t);
    HGLOBAL hGlob = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hGlob) {
        void* pMem = GlobalLock(hGlob);
        if (pMem) {
            memcpy(pMem, text.c_str(), bytes);
            GlobalUnlock(hGlob);
            if (!SetClipboardData(CF_UNICODETEXT, hGlob)) {
                GlobalFree(hGlob);
            }
        } else {
            GlobalFree(hGlob);
        }
    }
    CloseClipboard();
}

void MainWindow::show_ip_pool_picker() {
    if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) {
        return;
    }
    if (m_selectedProfileIndex < 0 || m_selectedProfileIndex >= static_cast<int>(m_profiles.size())) {
        return;
    }

    DnsProfile profile = m_profiles[m_selectedProfileIndex];
    if (profile.is_dhcp) {
        return;
    }

    std::vector<std::string> poolIps;
    auto addUniqueIp = [&](const std::string& ip) {
        if (ip.empty()) return;
        if (std::find(poolIps.begin(), poolIps.end(), ip) == poolIps.end()) {
            poolIps.push_back(ip);
        }
    };

    addUniqueIp(profile.primary_ipv4);
    addUniqueIp(profile.secondary_ipv4);
    for (const auto& ip : profile.ip_pool) {
        addUniqueIp(ip);
    }

    if (poolIps.empty()) {
        return;
    }

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    HMENU hSubPri = CreatePopupMenu();
    if (!hSubPri) {
        DestroyMenu(hMenu);
        return;
    }

    HMENU hSubSec = CreatePopupMenu();
    if (!hSubSec) {
        DestroyMenu(hSubPri);
        DestroyMenu(hMenu);
        return;
    }

    size_t maxItems = (std::min)(poolIps.size(), static_cast<size_t>(50));
    for (size_t i = 0; i < maxItems; ++i) {
        std::wstring ipWide = utf8_to_wide(poolIps[i]);
        UINT priFlags = MF_STRING | ((poolIps[i] == profile.primary_ipv4) ? MF_CHECKED : 0);
        AppendMenuW(hSubPri, priFlags, IDM_POOL_PRIMARY_BASE + i, ipWide.c_str());

        UINT secFlags = MF_STRING | ((poolIps[i] == profile.secondary_ipv4) ? MF_CHECKED : 0);
        AppendMenuW(hSubSec, secFlags, IDM_POOL_SECONDARY_BASE + i, ipWide.c_str());
    }

    AppendMenuW(hSubSec, MF_SEPARATOR, 0, nullptr);
    UINT noneFlags = MF_STRING | (profile.secondary_ipv4.empty() ? MF_CHECKED : 0);
    AppendMenuW(hSubSec, noneFlags, IDM_POOL_SECONDARY_NONE, L"Не использовать (только один IP)");

    if (!AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSubPri), L"Основной DNS")) {
        DestroyMenu(hSubPri);
        DestroyMenu(hSubSec);
        DestroyMenu(hMenu);
        return;
    }
    if (!AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSubSec), L"Резервный DNS")) {
        DestroyMenu(hSubSec);
        DestroyMenu(hMenu);
        return;
    }
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    for (size_t i = 0; i < maxItems; ++i) {
        std::wstring label = utf8_to_wide(poolIps[i]);
        if (poolIps[i] == profile.primary_ipv4) {
            label += L"  \u00B7 основной";
        } else if (poolIps[i] == profile.secondary_ipv4) {
            label += L"  \u00B7 резервный";
        }
        UINT flags = MF_STRING | ((poolIps[i] == profile.primary_ipv4) ? MF_CHECKED : 0);
        AppendMenuW(hMenu, flags, IDM_POOL_PRIMARY_BASE + i, label.c_str());
    }

    const auto defOpt = ConfigManager::get_default_preset_by_id(profile.id);

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_POOL_AUTO_PING, L"Автоподбор лучшего IP по задержке");
    if (defOpt && !defOpt->is_dhcp && !defOpt->primary_ipv4.empty()) {
        std::wstring defLabel = L"По умолчанию (" + utf8_to_wide(defOpt->primary_ipv4);
        if (!defOpt->secondary_ipv4.empty()) {
            defLabel += L", " + utf8_to_wide(defOpt->secondary_ipv4);
        }
        defLabel += L")";
        const bool isDefaultIps = (profile.primary_ipv4 == defOpt->primary_ipv4 &&
                                   profile.secondary_ipv4 == defOpt->secondary_ipv4 &&
                                   profile.ip_pool == defOpt->ip_pool);
        AppendMenuW(hMenu, MF_STRING | (isDefaultIps ? MF_CHECKED : 0), IDM_POOL_RESET_DEFAULT, defLabel.c_str());
    }

    POINT pt = {};
    RECT rcBtn = {};
    if (m_hBtnIpPool && GetWindowRect(m_hBtnIpPool, &rcBtn)) {
        pt.x = rcBtn.left;
        pt.y = rcBtn.bottom;
    } else {
        GetCursorPos(&pt);
    }

    int cmd = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, m_hWnd, nullptr);
    DestroyMenu(hMenu);

    if (!m_hWnd || !IsWindow(m_hWnd) || m_isDestroying.load()) {
        return;
    }

    auto commitPoolUpdate = [&]() {
        profile.ip_pool = poolIps;
        m_configManager->update_profile(profile);
        m_configManager->save_to_file();
        m_profiles = m_configManager->get_all_profiles();
        if (m_selectedProfileIndex >= 0 && m_selectedProfileIndex < static_cast<int>(m_profiles.size()) &&
            m_profiles[m_selectedProfileIndex].id == profile.id) {
            on_profile_selected();
        }
    };

    if (cmd >= IDM_POOL_PRIMARY_BASE && cmd < IDM_POOL_PRIMARY_BASE + static_cast<int>(maxItems)) {
        size_t idx = static_cast<size_t>(cmd - IDM_POOL_PRIMARY_BASE);
        std::string prevPri = profile.primary_ipv4;
        profile.primary_ipv4 = poolIps[idx];
        if (profile.secondary_ipv4 == poolIps[idx]) {
            profile.secondary_ipv4 = (prevPri != poolIps[idx]) ? prevPri : "";
        }
        commitPoolUpdate();
    } else if (cmd >= IDM_POOL_SECONDARY_BASE && cmd < IDM_POOL_SECONDARY_BASE + static_cast<int>(maxItems)) {
        size_t idx = static_cast<size_t>(cmd - IDM_POOL_SECONDARY_BASE);
        profile.secondary_ipv4 = (poolIps[idx] == profile.primary_ipv4) ? "" : poolIps[idx];
        commitPoolUpdate();
    } else if (cmd == IDM_POOL_SECONDARY_NONE) {
        profile.secondary_ipv4 = "";
        commitPoolUpdate();
    } else if (cmd == IDM_POOL_AUTO_PING) {
        if (m_isVerifyingSmartDns.exchange(true)) {
            return;
        }
        if (m_hBtnIpPool) {
            EnableWindow(m_hBtnIpPool, FALSE);
            SetWindowTextW(m_hBtnIpPool, L"Пинг...");
        }
        profile.ip_pool = poolIps;
        HWND targetWnd = m_hWnd;
        m_tasks.run([this, targetWnd, profile]() {
            auto verRes = quickdns::SmartDnsVerifier::verify_profile(profile, 2500, &m_isDestroying);
            if (m_isDestroying.load(std::memory_order_acquire)) {
                return;
            }
            auto* pRes = new quickdns::SmartDnsTrayResult();
            pRes->is_single_pool_ping = true;
            pRes->profile_id = profile.id;
            pRes->profile_name = utf8_to_wide(profile.name);
            pRes->best_primary_ip = verRes.best_primary_ip;
            pRes->best_secondary_ip = verRes.best_secondary_ip;
            pRes->best_primary_latency = (verRes.best_primary_latency >= 0)
                ? verRes.best_primary_latency
                : (verRes.doh_result.is_working ? verRes.doh_result.latency_ms : -1);
            for (const auto& c : verRes.candidate_ips) {
                if (c.is_alive && c.latency_ms >= 0) {
                    pRes->alive_ips.push_back(c.ip);
                }
            }
            if (m_isDestroying.load(std::memory_order_acquire) ||
                !PostMessageW(targetWnd, WM_APP_SMARTDNS_RESULT, 0, reinterpret_cast<LPARAM>(pRes))) {
                delete pRes;
            }
        });
    } else if (cmd == IDM_POOL_RESET_DEFAULT) {
        if (m_configManager->reset_profile_ips_to_default(profile.id)) {
            m_configManager->save_to_file();
            m_profiles = m_configManager->get_all_profiles();
            if (m_selectedProfileIndex >= 0 && m_selectedProfileIndex < static_cast<int>(m_profiles.size()) &&
                m_profiles[m_selectedProfileIndex].id == profile.id) {
                on_profile_selected();
            }
        }
    }
}

void MainWindow::show_tray_context_menu() {
    if (!m_hWnd || !IsWindow(m_hWnd) || m_isDestroying.load()) {
        return;
    }

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    const bool blockActions = (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load());
    const UINT actionDisableFlag = blockActions ? MF_GRAYED : 0;

    InsertMenuW(hMenu, static_cast<UINT>(-1), MF_BYPOSITION | MF_STRING, IDM_TRAY_SHOW, L"Открыть QuickDNS");
    InsertMenuW(hMenu, static_cast<UINT>(-1),
                MF_BYPOSITION | MF_STRING | (m_configManager->notifications_enabled() ? MF_CHECKED : MF_UNCHECKED),
                IDM_TRAY_NOTIFICATIONS, L"Показывать уведомления");
    if (HMENU icons = CreatePopupMenu()) {
        AppendMenuW(icons, MF_STRING, IDM_TRAY_ICON_DARK, L"Тёмный");
        AppendMenuW(icons, MF_STRING, IDM_TRAY_ICON_LIGHT, L"Светлый");
        CheckMenuRadioItem(icons, IDM_TRAY_ICON_DARK, IDM_TRAY_ICON_LIGHT,
                           dark_icon() ? IDM_TRAY_ICON_DARK : IDM_TRAY_ICON_LIGHT, MF_BYCOMMAND);
        if (!AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(icons), L"Значок"))
            DestroyMenu(icons);
    }
    InsertMenuW(hMenu, static_cast<UINT>(-1), MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

    // List presets
    std::string activeId = m_configManager->get_active_profile_id();
    size_t maxPresets = (std::min)(m_profiles.size(), static_cast<size_t>(IDM_TRAY_PRESET_LAST - IDM_TRAY_PRESET_FIRST + 1));
    maxPresets = (std::min)(maxPresets, static_cast<size_t>(50));
    for (size_t i = 0; i < maxPresets; ++i) {
        const auto& p = m_profiles[i];
        std::wstring pName = utf8_to_wide(p.name);
        if (p.is_smart_dns) {
            pName += L"  \u00B7 SmartDNS";
        }
        UINT flags = MF_BYPOSITION | MF_STRING | actionDisableFlag;
        if (p.id == activeId) {
            flags |= MF_CHECKED;
        }
        InsertMenuW(hMenu, static_cast<UINT>(-1), flags, IDM_TRAY_PRESET_FIRST + i, pName.c_str());
    }

    InsertMenuW(hMenu, static_cast<UINT>(-1), MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
    InsertMenuW(hMenu, static_cast<UINT>(-1), MF_BYPOSITION | MF_STRING | actionDisableFlag, IDM_TRAY_RESET_DHCP, L"Сбросить на DHCP");
    InsertMenuW(hMenu, static_cast<UINT>(-1), MF_BYPOSITION | MF_STRING | actionDisableFlag, IDM_TRAY_FLUSH_DNS, L"Сбросить DNS-кэш");
    InsertMenuW(hMenu, static_cast<UINT>(-1),
                MF_BYPOSITION | MF_STRING | ((blockActions || m_isVerifyingSmartDns.load()) ? MF_GRAYED : 0),
                IDM_TRAY_VERIFY_SMARTDNS, L"Проверить SmartDNS");
    InsertMenuW(hMenu, static_cast<UINT>(-1),
                MF_BYPOSITION | MF_STRING | ((blockActions || m_isCheckingUpdate.load()) ? MF_GRAYED : 0),
                IDM_TRAY_CHECK_UPDATE, L"Проверить обновления");
    InsertMenuW(hMenu, static_cast<UINT>(-1), MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
    InsertMenuW(hMenu, static_cast<UINT>(-1), MF_BYPOSITION | MF_STRING | actionDisableFlag, IDM_TRAY_EXIT, L"Выход");

    POINT pt{};
    GetCursorPos(&pt);
    HWND hFgTarget = get_modal_parent();
    if (hFgTarget) {
        SetForegroundWindow(hFgTarget);
    }
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, m_hWnd, nullptr);
    PostMessageW(m_hWnd, WM_NULL, 0, 0);
    DestroyMenu(hMenu);
}

void MainWindow::on_tray_preset_selected(int commandId) {
    if (m_modalDepth > 0 || m_isBusy.load() || m_isDownloadingUpdate.load() || m_isDestroying.load()) {
        return;
    }
    if (commandId < IDM_TRAY_PRESET_FIRST || commandId > IDM_TRAY_PRESET_LAST) {
        return;
    }
    size_t index = static_cast<size_t>(commandId - IDM_TRAY_PRESET_FIRST);
    if (index < m_profiles.size()) {
        m_selectedProfileIndex = static_cast<int>(index);
        ComboBox_SetCurSel(m_hComboProfile, m_selectedProfileIndex);
        on_profile_selected();
        apply_selected_dns();
    }
}
