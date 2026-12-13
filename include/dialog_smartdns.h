#pragma once

#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <optional>
#include <memory>
#include <mutex>
#include <thread>
#include <atomic>
#include "config_manager.h"
#include "smartdns_verifier.h"
#include "ui_palette.h"

namespace quickdns {

struct SmartDnsCategory {
    std::wstring name;
    std::vector<std::wstring> services;
};

struct SmartDnsEntry {
    std::string profile_id;
    std::wstring name;
    std::wstring website_url;
    std::wstring primary_ipv4;
    std::wstring secondary_ipv4;
    std::wstring doh_template;
    std::wstring location;
    std::wstring description;
    std::vector<SmartDnsCategory> categories;
    bool is_active = false;
    std::wstring doh_status;
    bool doh_working = false;
    int doh_latency_ms = -1;
    bool udp_alive = false;
    int ping_ms = -1;
    bool is_verified = false;
    std::vector<std::wstring> ip_pool;
    std::vector<DnsIpCandidate> candidates;
};

class SmartDnsDialog {
public:
    static std::optional<std::string> show(
        HWND hParent,
        HINSTANCE hInstance,
        const std::vector<DnsProfile>& profiles,
        const std::string& currentActiveId = "",
        bool isDarkMode = true,
        UiStyle uiStyle = UiStyle::Graphite,
        ConfigManager* pConfig = nullptr
    );

    int dp(int px) const;
    float dpf(float px) const;

private:
    SmartDnsDialog(
        HWND hParent,
        HINSTANCE hInstance,
        const std::vector<DnsProfile>& profiles,
        const std::string& currentActiveId,
        bool isDarkMode,
        UiStyle uiStyle = UiStyle::Graphite,
        ConfigManager* pConfig = nullptr
    );
    ~SmartDnsDialog();

    bool create_dialog_window();
    void apply_theme();
    void setup_fonts();
    void apply_fonts_to_controls();
    void create_controls();
    void populate_smartdns_data(const std::vector<DnsProfile>& profiles);
    void update_filtered_list();
    void update_action_buttons_state();
    void stop_verify_worker();
    void on_apply_selected();
    void on_pick_ip_from_pool();
    void on_open_website(size_t index);
    void on_verify_and_scrape_ips();
    void on_close();

    static LRESULT CALLBACK dialog_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK list_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK search_edit_subclass(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

    LRESULT handle_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_list_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    RECT get_search_box_rect() const;
    void reposition_controls();
    void recalculate_item_layouts();
    int calculate_item_height(Gdiplus::Graphics& g, const SmartDnsEntry& entry, int cardWidth) const;
    Gdiplus::RectF get_website_link_rect(int cardWidth, int cardY) const;
    std::wstring format_endpoints_line(const SmartDnsEntry& entry) const;
    std::wstring format_verified_line(const SmartDnsEntry& entry, const ColorPalette& pal, Gdiplus::Color& outColor) const;
    int get_item_at_point(int mouseY, int& outItemY) const;
    void draw_card_item(Gdiplus::Graphics& g, size_t index, int y, int width, int height, bool isSelected, bool isHovered);
    void draw_custom_button(DRAWITEMSTRUCT* pDis);
    void attach_button_effects(HWND hBtn, UINT_PTR subclassId);

    HWND m_hParent = nullptr;
    HINSTANCE m_hInstance = nullptr;
    HWND m_hWnd = nullptr;
    HWND m_hListWnd = nullptr;
    HWND m_hSearchEdit = nullptr;
    HWND m_hBtnApply = nullptr;
    HWND m_hBtnPickIp = nullptr;
    HWND m_hBtnWebsite = nullptr;
    HWND m_hBtnVerify = nullptr;
    HWND m_hBtnClose = nullptr;

    UINT m_dpi = 96;

    ConfigManager* m_pConfig = nullptr;
    std::atomic<bool> m_isVerifying{false};
    std::atomic<bool> m_cancelVerify{false};
    std::thread m_verifyThread;
    std::mutex m_verifyMutex;
    std::vector<SmartDnsVerificationResult> m_pendingVerifyResults;
    bool m_hasVerifyResults = false;

    std::wstring m_statusText;
    bool m_searchEditFocused = false;
    bool m_searchEditHovered = false;
    bool m_listFocused = false;

    bool m_isDarkMode = true;
    UiStyle m_uiStyle = UiStyle::Graphite;
    HBRUSH m_hbrBg = nullptr;
    HBRUSH m_hbrCard = nullptr;
    HBRUSH m_hbrInput = nullptr;

    HFONT m_hFontRegular = nullptr;
    HFONT m_hFontSemibold = nullptr;

    // Cached GDI+ fonts (Segoe UI Variable Text + Cascadia Mono, weights 400 & 600 only)
    std::unique_ptr<Gdiplus::Font> m_gpTitle;
    std::unique_ptr<Gdiplus::Font> m_gpBody;
    std::unique_ptr<Gdiplus::Font> m_gpCardTitle;
    std::unique_ptr<Gdiplus::Font> m_gpSmall;
    std::unique_ptr<Gdiplus::Font> m_gpMono;
    std::unique_ptr<Gdiplus::Font> m_gpMonoSmall;
    float m_websiteLinkWidth = 0.0f;

    std::vector<SmartDnsEntry> m_allEntries;
    std::vector<size_t> m_filteredIndices;
    std::vector<int> m_itemHeights;
    std::vector<int> m_itemYPositions;
    int m_totalContentHeight = 0;
    std::string m_currentActiveId;
    std::wstring m_searchQuery;

    int m_selectedIndex = 0;
    int m_hoveredIndex = -1;
    int m_hoveredLinkIndex = -1;
    int m_scrollOffset = 0;
    int m_wheelAccum = 0;
    bool m_isDraggingScroll = false;
    bool m_scrollThumbHovered = false;
    int m_dragStartY = 0;
    int m_dragStartOffset = 0;

    std::optional<std::string> m_selectedProfileId;
    bool m_finished = false;
};

} // namespace quickdns
