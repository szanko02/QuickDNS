#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "dns_manager.h"
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <memory>
#include <optional>
#include <thread>
#include <atomic>
#include <mutex>
#include "config_manager.h"
#include "app_updater.h"
#include "background_tasks.h"
#include "resource.h"
#include "ui_palette.h"

#ifndef IDC_BTN_STYLE_TOGGLE
#define IDC_BTN_STYLE_TOGGLE 1030
#endif

// Custom window messages
#define WM_APP_TRAYMSG          (WM_APP + 1)
#define WM_APP_DNS_APPLIED      (WM_APP + 2)
#define WM_APP_REFRESH_STATUS   (WM_APP + 3)
#define WM_APP_PING_UPDATED     (WM_APP + 4)
#define WM_APP_RESTORE_INSTANCE (WM_APP + 5)
#define WM_APP_UPDATE_RESULT    (WM_APP + 6)
#define WM_APP_DOWNLOAD_RESULT  (WM_APP + 7)
#define WM_APP_SMARTDNS_RESULT  (WM_APP + 8)
#define WM_APP_EXIT_FOR_UPDATE  (WM_APP + 9)

namespace quickdns {

struct ColorPalette;

struct DnsApplyResult {
    bool success = false;
    bool is_dhcp = false;
    bool ipv6_warning = false;
    std::string profile_id;
    std::wstring profile_name;
    std::wstring message;
};

struct DownloadUpdateResult {
    bool success = false;
    std::wstring errorMessage;
    std::wstring errorTitle;
};

struct SmartDnsTrayResult {
    int found_new = 0;
    bool is_single_pool_ping = false;
    std::string profile_id;
    std::wstring profile_name;
    std::string best_primary_ip;
    std::string best_secondary_ip;
    int best_primary_latency = -1;
    std::vector<std::string> alive_ips;
};

} // namespace quickdns

class MainWindow {
public:
    MainWindow();
    ~MainWindow();

    bool initialize(HINSTANCE hInstance, int nCmdShow);
    int run_message_loop();
    void restore_from_tray();

    bool is_dark_mode() const { return m_isDarkMode; }
    quickdns::UiStyle get_ui_style() const { return m_uiStyle; }
    HFONT get_font_regular() const { return m_hFontRegular; }
    UINT get_dpi() const { return m_dpi; }
    COLORREF sample_canvas_color_for_child(HWND hChild, const quickdns::ColorPalette& pal) const;
    void paint_child_canvas_backdrop(Gdiplus::Graphics& g, HWND hChild, const quickdns::ColorPalette& pal) const;

private:
    struct ModalDepthGuard;

    static LRESULT CALLBACK window_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK graph_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_graph_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    // Initialization & lifecycle helpers
    void register_window_class();
    void create_controls();
    void reposition_controls();
    void apply_modern_theme();
    void setup_fonts();
    bool dark_icon() const;
    void refresh_icons();
    void setup_tray_icon();
    void remove_tray_icon();
    void toggle_notifications();
    void update_header_button(HWND button, const wchar_t* action, bool initial);
    void update_notification_button(bool initial);
    void show_tray_notification(const std::wstring& title, const std::wstring& message);
    HWND get_modal_parent() const;
    void drain_pending_app_messages(HWND hWnd);
    UINT query_window_dpi(HWND hWnd) const;
    int dpi_scale(int px) const;
    float dpi_scale_f(float px) const;

    // Background Real-Time Ping Monitor
    void start_ping_worker();
    void stop_ping_worker();
    void trigger_immediate_ping();
    void update_ping_target_ip();

    // Data binding & UI updates
    void refresh_network_adapters();
    void populate_profiles_combobox();
    void auto_sync_profile_with_adapter();
    void update_status_card();
    void on_adapter_changed();
    void on_profile_selected();

    // App Update
    void check_manual_update();
    void prompt_and_install_update(const quickdns::ReleaseInfo& info);

    // Custom Graphical Rendering
    void draw_custom_button(DRAWITEMSTRUCT* pDis);
    void draw_header_icon_button(DRAWITEMSTRUCT* pDis);
    void draw_style_toggle_button(DRAWITEMSTRUCT* pDis);
    void draw_sparkline(HWND hWnd, HDC hdc);
    void draw_combobox_item(DRAWITEMSTRUCT* pDis);
    void attach_button_effects(HWND hBtn, UINT_PTR subclassId);
    void attach_combobox_effects(HWND hCombo, UINT_PTR subclassId);
    void set_static_text(HWND hCtrl, const wchar_t* text);
    COLORREF get_status_node_color(const quickdns::ColorPalette& pal) const;
    void invalidate_status_node();

    // Theme & Visual Style Management
    void refresh_appearance();
    void apply_theme(bool isDark);
    void toggle_theme();
    void apply_ui_style(quickdns::UiStyle style);
    void toggle_ui_style();

    // DNS Actions
    void apply_selected_dns();
    void reset_to_dhcp();
    void flush_dns_cache();
    void open_add_profile_dialog();
    void open_benchmark_dialog();
    void open_smartdns_catalog_dialog();
    void open_ai_check_dialog();
    void open_windows_network_settings();
    void copy_text_to_clipboard(const std::wstring& text);
    void show_ip_pool_picker();

    // Tray Menu
    void show_tray_context_menu();
    void on_tray_preset_selected(int commandId);

    // Members
    HINSTANCE m_hInstance = nullptr;
    HWND m_hWnd = nullptr;
    UINT m_dpi = 96;
    HFONT m_hFontRegular = nullptr;
    HFONT m_hFontMedium = nullptr;
    HFONT m_hFontHeader = nullptr;
    HFONT m_hFontMonospace = nullptr;
    HFONT m_hFontMonoSmall = nullptr;
    HFONT m_hFontSmall = nullptr;

    // Custom Theme Brushes
    HBRUSH m_hbrBg = nullptr;
    HBRUSH m_hbrCard = nullptr;
    bool m_isDarkMode = true;
    quickdns::UiStyle m_uiStyle = quickdns::UiStyle::Graphite;

    // Shared Layout Geometry (single source of truth for WM_PAINT & controls)
    RECT m_rcStatusCard = {};
    RECT m_rcStatusDot = {};
    RECT m_rcIpField = {};
    RECT m_rcDohField = {};
    int m_sepY = 0;
    int m_scrollY = 0;
    int m_scrollMax = 0;
    void scroll_to(int y);

    // Controls
    HWND m_hTitleLabel = nullptr;
    HWND m_hComboAdapter = nullptr;
    HWND m_hComboProfile = nullptr;
    HWND m_hBtnThemeToggle = nullptr;
    HWND m_hBtnIconToggle = nullptr;
    HWND m_hBtnNotifications = nullptr;
    HWND m_hBtnStyleToggle = nullptr;
    HWND m_hToolTip = nullptr;

    HWND m_hLblAdapter = nullptr;
    HWND m_hLblProfile = nullptr;
    HWND m_hLblIp = nullptr;
    HWND m_hEditProfileIp = nullptr;
    HWND m_hBtnIpPool = nullptr;
    HWND m_hBtnCopyIp = nullptr;
    HWND m_hLblDoh = nullptr;
    HWND m_hEditProfileDoh = nullptr;
    HWND m_hBtnCopyDoh = nullptr;

    HWND m_hBtnApply = nullptr;
    HWND m_hBtnBenchmark = nullptr;
    HWND m_hBtnSmartDnsCatalog = nullptr;
    HWND m_hBtnAiCheck = nullptr;
    HWND m_hBtnResetDhcp = nullptr;
    HWND m_hBtnFlushDns = nullptr;
    HWND m_hBtnWinNetwork = nullptr;
    HWND m_hBtnAddProfile = nullptr;
    HWND m_hBtnDeleteProfile = nullptr;
    HWND m_hBtnCheckUpdate = nullptr;

    HWND m_hStatusAdapterName = nullptr;
    HWND m_hStatusDnsList = nullptr;
    HWND m_hStatusBadge = nullptr;
    HWND m_hStatusMatch = nullptr;
    HWND m_hGraphWnd = nullptr;
    HWND m_hProfileDetails = nullptr;
    HWND m_hFooterVersion = nullptr;

    // System Tray, Modal & Shutdown State
    NOTIFYICONDATAW m_nid = {};
    bool m_trayIconAdded = false;
    bool m_inTray = false;
    bool m_forceExit = false;
    int m_modalDepth = 0;
    std::optional<quickdns::ReleaseInfo> m_deferredUpdateInfo;
    UINT m_msgRestoreInstance = 0;

    // Business Logic Engines
    std::unique_ptr<quickdns::DnsManager> m_dnsManager;
    std::unique_ptr<ConfigManager> m_configManager;

    std::vector<quickdns::NetworkAdapterInfo> m_adapters;
    std::vector<DnsProfile> m_profiles;
    int m_selectedAdapterIndex = -1;
    int m_selectedProfileIndex = -1;

    std::atomic<bool> m_isBusy{false};
    std::atomic<bool> m_isCheckingUpdate{false};
    std::atomic<bool> m_isDownloadingUpdate{false};
    std::atomic<bool> m_isVerifyingSmartDns{false};
    std::atomic<bool> m_isDestroying{false};

    quickdns::BackgroundTasks m_tasks;

    // Ping Monitor State
    std::thread m_pingWorker;
    std::atomic<bool> m_stopPingWorker{false};
    std::atomic<bool> m_pingImmediate{false};
    std::mutex m_pingMutex;
    std::mutex m_historyMutex;
    std::string m_pingTargetIp;
    std::string m_pingTargetDoh;
    std::vector<int> m_latencyHistory;
    std::atomic<int> m_currentPingMs{-1};
};
