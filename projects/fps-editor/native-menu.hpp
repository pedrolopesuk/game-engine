#pragma once

// Native Win32 menu bar for the editor window. Menus are real HMENUs (system keyboard navigation,
// mnemonics, accelerator text, disabled/checked states); WM_COMMAND ids are queued for the editor
// loop. The bar is painted dark through the UAH menu-bar messages and popups use the system dark
// menu theme where the OS supports it. Non-Windows builds get an inert implementation.

#include <SDL3/SDL.h>

#include <algorithm>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fps::editor {

struct NativeMenuEntry {
    int id = 0;                  // 0 inserts a separator
    const char *label = nullptr; // UTF-8; '&' marks the mnemonic, '\t' starts the shortcut text
};

struct NativeMenuColumn {
    const char *title = nullptr;
    std::vector<NativeMenuEntry> entries;
};

#ifdef _WIN32

class NativeMenu {
  public:
    NativeMenu() = default;
    NativeMenu(const NativeMenu &) = delete;
    NativeMenu &operator=(const NativeMenu &) = delete;
    ~NativeMenu() {
        detach();
    }

    // Builds the menu bar and grows the window so the client area keeps its size.
    bool attach(SDL_Window *window, const std::vector<NativeMenuColumn> &columns) {
        hwnd_ = static_cast<HWND>(SDL_GetPointerProperty(
            SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        if (!hwnd_)
            return false;
        // Let Alt/mnemonics reach the system menu loop; F10 is filtered below for Play/Stop.
        SDL_SetHint(SDL_HINT_WINDOWS_ENABLE_MENU_MNEMONICS, "1");
        enableDarkMode();
        menu_ = CreateMenu();
        for (const auto &column : columns) {
            HMENU popup = CreatePopupMenu();
            for (const auto &entry : column.entries) {
                if (entry.id == 0)
                    AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
                else
                    AppendMenuW(popup, MF_STRING, static_cast<UINT_PTR>(entry.id),
                                wide(entry.label).c_str());
            }
            AppendMenuW(menu_, MF_POPUP, reinterpret_cast<UINT_PTR>(popup),
                        wide(column.title).c_str());
        }
        RECT client{};
        GetClientRect(hwnd_, &client);
        SetMenu(hwnd_, menu_);
        RECT outer = client;
        AdjustWindowRectEx(&outer, static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE)), TRUE,
                           static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_EXSTYLE)));
        SetWindowPos(hwnd_, nullptr, 0, 0, outer.right - outer.left, outer.bottom - outer.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        instance() = this;
        original_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&procedure)));
        DrawMenuBar(hwnd_);
        return true;
    }

    void setEnabled(int id, bool enabled) {
        if (menu_)
            EnableMenuItem(menu_, static_cast<UINT>(id),
                           MF_BYCOMMAND | (enabled ? MF_ENABLED : MF_GRAYED));
    }

    void setChecked(int id, bool checked) {
        if (menu_)
            CheckMenuItem(menu_, static_cast<UINT>(id),
                          MF_BYCOMMAND | (checked ? MF_CHECKED : MF_UNCHECKED));
    }

    void setLabel(int id, const char *label) {
        if (!menu_)
            return;
        const auto text = wide(label);
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_STRING;
        info.dwTypeData = const_cast<wchar_t *>(text.c_str());
        SetMenuItemInfoW(menu_, static_cast<UINT>(id), FALSE, &info);
    }

    std::vector<int> takeCommands() {
        std::vector<int> result;
        result.swap(commands_);
        return result;
    }

  private:
    // Undocumented-but-stable UAH menu-bar drawing messages (used by Notepad++ and others).
    static constexpr UINT uahDrawMenu = 0x0091;
    static constexpr UINT uahDrawMenuItem = 0x0092;
    struct UahMenu {
        HMENU menu;
        HDC dc;
        DWORD flags;
    };
    struct UahMenuItem {
        int position;
        DWORD metrics[8];
        DWORD popupWidths[4];
        DWORD updateMaxWidths;
    };
    struct UahDrawMenuItem {
        DRAWITEMSTRUCT item;
        UahMenu menu;
        UahMenuItem menuItem;
    };

    static constexpr COLORREF barColor = RGB(21, 21, 21);
    static constexpr COLORREF hotColor = RGB(52, 52, 52);
    static constexpr COLORREF openColor = RGB(64, 64, 64);
    static constexpr COLORREF textColor = RGB(222, 222, 222);
    static constexpr COLORREF disabledTextColor = RGB(110, 110, 110);

    static NativeMenu *&instance() {
        static NativeMenu *value = nullptr;
        return value;
    }

    static std::wstring wide(const char *text) {
        if (!text)
            return {};
        const int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
        std::wstring result(static_cast<std::size_t>(std::max(length, 1)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text, -1, result.data(), length);
        result.resize(std::wcslen(result.c_str()));
        return result;
    }

    void enableDarkMode() {
        if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
            using SetAttribute = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
            if (auto set = reinterpret_cast<SetAttribute>(
                    reinterpret_cast<void *>(GetProcAddress(dwm, "DwmSetWindowAttribute")))) {
                const BOOL dark = TRUE;
                set(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
                // Windows 11: caption matches the menu bar and toolbar exactly.
                const COLORREF caption = barColor;
                set(hwnd_, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
            }
        }
        // uxtheme ordinals 135 (SetPreferredAppMode) and 136 (FlushMenuThemes) switch popup menus
        // to the system dark theme on Windows 10 1903+; older systems keep light popups.
        if (HMODULE theme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            using SetMode = int(WINAPI *)(int);
            using Flush = void(WINAPI *)();
            auto setMode = reinterpret_cast<SetMode>(
                reinterpret_cast<void *>(GetProcAddress(theme, MAKEINTRESOURCEA(135))));
            auto flush = reinterpret_cast<Flush>(
                reinterpret_cast<void *>(GetProcAddress(theme, MAKEINTRESOURCEA(136))));
            if (setMode)
                setMode(2 /* ForceDark */);
            if (flush)
                flush();
        }
    }

    void detach() {
        if (hwnd_ && original_ && IsWindow(hwnd_))
            SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(original_));
        if (instance() == this)
            instance() = nullptr;
        original_ = nullptr;
        hwnd_ = nullptr;
        menu_ = nullptr;
    }

    // Paints over the 1 px light line Windows draws between the menu bar and the client area.
    void paintMenuSeparator() {
        MENUBARINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMenuBarInfo(hwnd_, OBJID_MENU, 0, &info))
            return;
        RECT client{};
        GetClientRect(hwnd_, &client);
        MapWindowPoints(hwnd_, nullptr, reinterpret_cast<POINT *>(&client), 2);
        RECT window{};
        GetWindowRect(hwnd_, &window);
        OffsetRect(&client, -window.left, -window.top);
        RECT line = client;
        line.bottom = line.top;
        line.top--;
        HDC dc = GetWindowDC(hwnd_);
        HBRUSH brush = CreateSolidBrush(barColor);
        FillRect(dc, &line, brush);
        DeleteObject(brush);
        ReleaseDC(hwnd_, dc);
    }

    LRESULT handle(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
        case WM_COMMAND:
            if (HIWORD(wParam) == 0 && lParam == 0) {
                commands_.push_back(LOWORD(wParam));
                return 0;
            }
            break;
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            f10_ = wParam == VK_F10;
            break;
        case WM_SYSCOMMAND:
            // F10 is the editor's Stop key; do not let it also enter menu mode.
            if ((wParam & 0xFFF0) == SC_KEYMENU && f10_) {
                f10_ = false;
                return 0;
            }
            break;
        case uahDrawMenu: {
            const auto *draw = reinterpret_cast<const UahMenu *>(lParam);
            MENUBARINFO info{};
            info.cbSize = sizeof(info);
            GetMenuBarInfo(hwnd, OBJID_MENU, 0, &info);
            RECT window{};
            GetWindowRect(hwnd, &window);
            RECT bar = info.rcBar;
            OffsetRect(&bar, -window.left, -window.top);
            HBRUSH brush = CreateSolidBrush(barColor);
            FillRect(draw->dc, &bar, brush);
            DeleteObject(brush);
            return 0;
        }
        case uahDrawMenuItem: {
            auto *draw = reinterpret_cast<UahDrawMenuItem *>(lParam);
            wchar_t text[128]{};
            MENUITEMINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = MIIM_STRING;
            info.dwTypeData = text;
            info.cch = static_cast<UINT>(std::size(text) - 1);
            GetMenuItemInfoW(draw->menu.menu, static_cast<UINT>(draw->menuItem.position), TRUE,
                             &info);
            const UINT state = draw->item.itemState;
            const COLORREF fill = (state & ODS_SELECTED)   ? openColor
                                  : (state & ODS_HOTLIGHT) ? hotColor
                                                           : barColor;
            HBRUSH brush = CreateSolidBrush(fill);
            FillRect(draw->item.hDC, &draw->item.rcItem, brush);
            DeleteObject(brush);
            SetBkMode(draw->item.hDC, TRANSPARENT);
            SetTextColor(draw->item.hDC, (state & (ODS_GRAYED | ODS_DISABLED | ODS_INACTIVE))
                                             ? disabledTextColor
                                             : textColor);
            UINT format = DT_CENTER | DT_SINGLELINE | DT_VCENTER;
            if (state & ODS_NOACCEL)
                format |= DT_HIDEPREFIX;
            DrawTextW(draw->item.hDC, text, -1, &draw->item.rcItem, format);
            return 0;
        }
        case WM_NCPAINT:
        case WM_NCACTIVATE: {
            const LRESULT result = CallWindowProcW(original_, hwnd, message, wParam, lParam);
            paintMenuSeparator();
            return result;
        }
        default:
            break;
        }
        return CallWindowProcW(original_, hwnd, message, wParam, lParam);
    }

    static LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        if (NativeMenu *menu = instance())
            return menu->handle(hwnd, message, wParam, lParam);
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    HWND hwnd_ = nullptr;
    HMENU menu_ = nullptr;
    WNDPROC original_ = nullptr;
    std::vector<int> commands_;
    bool f10_ = false;
};

#else

class NativeMenu {
  public:
    bool attach(SDL_Window *, const std::vector<NativeMenuColumn> &) {
        return false;
    }
    void setEnabled(int, bool) {}
    void setChecked(int, bool) {}
    void setLabel(int, const char *) {}
    std::vector<int> takeCommands() {
        return {};
    }
};

#endif

} // namespace fps::editor
