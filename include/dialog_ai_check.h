#pragma once

#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <optional>
#include <memory>
#include <atomic>
#include <mutex>
#include <thread>
#include "config_manager.h"
#include "ai_checker.h"
#include "ui_palette.h"

namespace quickdns {

struct AiCheckRowItem {
    DnsProfile profile;
    ProfileAiCheckResult result;
    bool is_completed = false;
    bool is_best = false;
};

class AiCheckDialog {
public:
    static std::optional<std::string> show(
        HWND hParent,
        HINSTANCE hInstance,
        const std::vector<DnsProfile>& profiles,
        const std::string& currentActiveId = "",
        bool isDarkMode = true,
        UiStyle uiStyle = UiStyle::Graphite
    );

    int dp(int px) const;
    float dpf(float px) const;

private:
    AiCheckDialog(
        HWND hParent,
        HINSTANCE hInstance,
        const std::vector<DnsProfile>& profiles,
        const std::string& currentActiveId,
        bool isDarkMode,
        UiStyle uiStyle = UiStyle::Graphite
    );
    ~AiCheckDialog();

    bool create_dialog_window();
    void apply_theme();
    void setup_fonts();
    void apply_fonts_to_controls();
    void create_controls();
    void reposition_controls();
    int get_row_height() const;
    int get_row_gap() const;
    int get_row_step() const;

    void start_check();
    void stop_check();
    void update_best_verdict_locked();
    void sort_rows_locked();

    bool can_apply_locked() const;
    void update_apply_button();
    void on_apply();
    void on_recheck();
    void on_close();

    static LRESULT CALLBACK dialog_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK list_proc_thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_list_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    struct ColumnLayout {
        float dotCenterX = 0.0f;
        float profileLeft = 0.0f;
        float profileRight = 0.0f;
        float svcStart = 0.0f;
        float svcWidth = 0.0f;
        float totalLeft = 0.0f;
        float totalRight = 0.0f;
    };

    ColumnLayout compute_columns(int itemWidth) const;
    void draw_list_item(Gdiplus::Graphics& g, size_t rowIdx, int y, int width, int height, bool isSelected, bool isHovered, bool listFocused);
    void draw_service_cell(Gdiplus::Graphics& g, const ColorPalette& pal, const AiServiceCheckResult& svc, float x, float y, float w, float h);
    void draw_custom_button(DRAWITEMSTRUCT* pDis);
    void attach_button_effects(HWND hBtn, UINT_PTR subclassId);

    HWND m_hParent = nullptr;
    HINSTANCE m_hInstance = nullptr;
    HWND m_hWnd = nullptr;
    HWND m_hListWnd = nullptr;

    HWND m_hBtnApply = nullptr;
    HWND m_hBtnRecheck = nullptr;
    HWND m_hBtnClose = nullptr;

    UINT m_dpi = 96;
    bool m_isDarkMode = true;
    UiStyle m_uiStyle = UiStyle::Graphite;

    HFONT m_hFontRegular = nullptr;
    HFONT m_hFontSemibold = nullptr;

    std::unique_ptr<Gdiplus::Font> m_gpHeaderTitle;
    std::unique_ptr<Gdiplus::Font> m_gpBodySemibold;
    std::unique_ptr<Gdiplus::Font> m_gpSmall;
    std::unique_ptr<Gdiplus::Font> m_gpMonoSmall;
    std::unique_ptr<Gdiplus::Font> m_gpMonoScore;

    std::vector<AiCheckRowItem> m_rows;
    std::string m_currentActiveId;
    ClientIpInfo m_clientIpInfo;
    bool m_clientIpFetched = false;

    std::wstring m_verdictTitle;
    std::wstring m_verdictSub;
    int m_completedCount = 0;
    int m_bestRowIndex = -1;

    mutable std::mutex m_mutex;
    std::thread m_checkThread;
    std::atomic<bool> m_cancelFlag{false};
    std::atomic<bool> m_isChecking{false};

    int m_selectedIndex = 0;
    int m_hoveredIndex = -1;
    int m_scrollOffset = 0;
    int m_wheelAccum = 0;
    bool m_isDraggingScroll = false;
    bool m_scrollThumbHovered = false;
    int m_dragStartY = 0;
    int m_dragStartOffset = 0;
    bool m_userChangedSelection = false;

    std::optional<std::string> m_selectedProfileId;
    bool m_finished = false;
};

} // namespace quickdns
