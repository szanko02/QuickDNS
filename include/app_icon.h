#pragma once

#include "ui_palette.h"
#include "resource.h"

namespace quickdns {

void sync_shortcut_icons(bool dark);

inline HICON app_icon(HINSTANCE instance, bool dark, UINT dpi, int size) {
    const int pixels = MulDiv(size, dpi, 96);
    const int id = dark ? IDI_APP_ICON : IDI_APP_GLASS;
    return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(id), IMAGE_ICON,
                                         pixels, pixels, LR_SHARED));
}

inline void set_window_icons(HWND window, HINSTANCE instance, bool dark, UINT dpi) {
    if (auto icon = app_icon(instance, dark, dpi, 32))
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
    if (auto icon = app_icon(instance, dark, dpi, 16))
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
}

inline void inherit_window_icons(HWND window, HWND parent) {
    for (auto size : {ICON_BIG, ICON_SMALL}) {
        if (auto icon = SendMessageW(parent, WM_GETICON, size, 0))
            SendMessageW(window, WM_SETICON, size, icon);
    }
}

} // namespace quickdns
