#pragma once

#include <wx/menu.h>
#include "mmComboBoxPalette.h"
#include "mmNativePaletteChrome.h"

// Apply colours before insertion, so wxWidgets itself sets up owner-drawn
// items, shared margins, accelerators, check marks and radio groups. Do not
// replace the HMENU or intercept any menu command. Explicit swatches win.
#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0) && wxUSE_OWNER_DRAWN
#include <wx/dc.h>
#include <wx/msw/wrapwin.h>
#include <wx/bmpbndl.h>
#include <map>
#include <cmath>

// Native menu popups retain their HWND, native menu loop and hit testing.
// Only our registered HMENUs receive the custom frame. The DWM frame
// is suppressed separately from the strip actually painted by USER32.
class mmPalettePopupChrome
{
public:
    static void Add(HMENU menu, COLORREF colour, COLORREF background, bool custom)
    {
        if (!menu)
            return;
        s_menus[menu] = {colour, background, custom};
        if (!s_hook)
            s_hook = ::SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW,
                nullptr, OnPopupShown, ::GetCurrentProcessId(), ::GetCurrentThreadId(),
                WINEVENT_OUTOFCONTEXT);
        if (!s_popupHook)
            s_popupHook = ::SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPSTART,
                nullptr, OnPopupShown, ::GetCurrentProcessId(), ::GetCurrentThreadId(),
                WINEVENT_OUTOFCONTEXT);
    }

    static void Remove(HMENU menu)
    {
        if (!menu)
            return;
        s_menus.erase(menu);
        if (s_menus.empty()) {
            if (s_hook) ::UnhookWinEvent(s_hook);
            if (s_popupHook) ::UnhookWinEvent(s_popupHook);
            s_hook = s_popupHook = nullptr;
        }
    }

private:
    struct Colours
    {
        COLORREF border;
        COLORREF background;
        bool custom;
    };

    static void SetNativeFrameSuppressed(HWND hwnd, bool suppress)
    {
        const HMODULE dwm = ::LoadLibraryExW(L"dwmapi.dll", nullptr,
            LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dwm)
            return;
        using SetAttribute = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        const auto set = reinterpret_cast<SetAttribute>(::GetProcAddress(dwm, "DwmSetWindowAttribute"));
        if (set) {
            // DWMWA_BORDER_COLOR = 34, DWMWA_COLOR_NONE = 0xfffffffe.
            // Prevent DWM drawing a second border outside our own border.
            const COLORREF border = suppress ? 0xfffffffe : 0xffffffff;
            set(hwnd, 34, &border, sizeof(border));
            // DWMWA_NCRENDERING_POLICY = 2, DWMNCRP_DISABLED = 1.
            // Only the native menu popup is affected, never the main frame.
            const DWORD policy = suppress ? 1 : 0;
            set(hwnd, 2, &policy, sizeof(policy));
        }
        ::FreeLibrary(dwm);
    }

    static void PaintFrame(HWND hwnd, HMENU menu, const Colours& colours)
    {
        RECT window{}, client{};
        POINT origin{};
        if (!::IsWindowVisible(hwnd) || !::GetWindowRect(hwnd, &window)
            || !::GetClientRect(hwnd, &client) || !::ClientToScreen(hwnd, &origin))
            return;
        const LONG width = window.right - window.left;
        const LONG height = window.bottom - window.top;
        ::OffsetRect(&client, origin.x - window.left, origin.y - window.top);
        if (client.left < 0 || client.top < 0 || client.right > width
            || client.bottom > height || ::IsRectEmpty(&client))
            return;

        // Some native themes draw an additional edge inside the window,
        // beyond the non-client strip. Limit the repaint to the true
        // margins outside every visible menu item (including submenu arrows).
        // Never paint over the large top/bottom margins of a scrolling menu.
        RECT items{};
        bool haveItems = false;
        const int count = ::GetMenuItemCount(menu);
        for (int i = 0; i < count; ++i) {
            RECT item{}, clipped{};
            if (::GetMenuItemRect(nullptr, menu, static_cast<UINT>(i), &item)
                && ::IntersectRect(&clipped, &item, &window)) {
                if (haveItems)
                    ::UnionRect(&items, &items, &clipped);
                else
                    items = clipped;
                haveItems = true;
            }
        }
        if (haveItems) {
            ::OffsetRect(&items, -window.left, -window.top);
            if (items.left >= client.left && items.left <= 8)
                client.left = items.left;
            if (items.top >= client.top && items.top <= 8)
                client.top = items.top;
            if (items.right <= client.right && width - items.right <= 8)
                client.right = items.right;
            if (items.bottom <= client.bottom && height - items.bottom <= 8)
                client.bottom = items.bottom;
        }
        if (client.left > 8 || client.top > 8 || width - client.right > 8
            || height - client.bottom > 8 || ::IsRectEmpty(&client))
            return;

        HDC dc = ::GetWindowDC(hwnd);
        if (!dc)
            return;
        if (const int saved = ::SaveDC(dc)) {
            ::ExcludeClipRect(dc, client.left, client.top, client.right, client.bottom);
            const RECT bounds{0, 0, width, height};
            mmNativePalette::Fill(dc, bounds, colours.background);
            mmNativePalette::DrawBlueFocus(dc, bounds, colours.border);
            ::RestoreDC(dc, saved);
        }
        ::ReleaseDC(hwnd, dc);
    }

    static LRESULT CALLBACK FrameProc(HWND hwnd, UINT msg, WPARAM wParam,
        LPARAM lParam, UINT_PTR id, DWORD_PTR data)
    {
        if (msg == WM_NCDESTROY || (msg == WM_SHOWWINDOW && !wParam)) {
            ::RemoveWindowSubclass(hwnd, FrameProc, id);
            if (msg != WM_NCDESTROY)
                SetNativeFrameSuppressed(hwnd, false);
            return ::DefSubclassProc(hwnd, msg, wParam, lParam);
        }
        const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
        if (msg == WM_NCPAINT || msg == WM_PAINT || msg == WM_NCACTIVATE) {
            // Native dispatch may have destroyed or reused the popup.
            DWORD_PTR current{};
            if (::IsWindow(hwnd) && ::GetWindowSubclass(hwnd, FrameProc, id, &current)
                && current == data) {
                const auto menu = reinterpret_cast<HMENU>(current);
                const auto found = s_menus.find(menu);
                if (found != s_menus.end())
                    PaintFrame(hwnd, menu, found->second);
            }
        }
        return result;
    }

    static void ApplyFrame(HWND hwnd, HMENU menu, const Colours& colours)
    {
        if (!colours.custom) {
            mmNativePalette::ApplyPopupFrame(hwnd, colours.border);
            return;
        }
        DWORD_PTR current{};
        if (!::GetWindowSubclass(hwnd, FrameProc, 1, &current)
            || current != reinterpret_cast<DWORD_PTR>(menu)) {
            if (!::SetWindowSubclass(hwnd, FrameProc, 1, reinterpret_cast<DWORD_PTR>(menu)))
                return;
            SetNativeFrameSuppressed(hwnd, true);
        }
        PaintFrame(hwnd, menu, colours);
    }

    static BOOL CALLBACK ThemePopup(HWND hwnd, LPARAM)
    {
        if (!::IsWindowVisible(hwnd))
            return TRUE;
        wchar_t name[32]{};
        if (!::GetClassNameW(hwnd, name, 32) || ::lstrcmpW(name, L"#32768") != 0)
            return TRUE;
        MENUBARINFO info{};
        info.cbSize = sizeof(info);
        // The popup accessibility object varies across Windows versions.
        // Require an exact registered HMENU before recolouring any HWND.
        for (const LONG object : {LONG(OBJID_CLIENT), LONG(OBJID_MENU)}) {
            info = {};
            info.cbSize = sizeof(info);
            if (::GetMenuBarInfo(hwnd, object, 0, &info)) {
                const auto menu = s_menus.find(info.hMenu);
                if (menu != s_menus.end()) {
                    ApplyFrame(hwnd, menu->first, menu->second);
                    return TRUE;
                }
            }
        }
        return TRUE;
    }

    static void CALLBACK OnPopupShown(HWINEVENTHOOK, DWORD event, HWND hwnd,
        LONG object, LONG child, DWORD, DWORD)
    {
        if (event == EVENT_SYSTEM_MENUPOPUPSTART) {
            // The accessibility event may identify the menu owner instead of
            // the popup. Restrict enumeration to this UI thread and still
            // require the popup's exact registered HMENU.
            ::EnumThreadWindows(::GetCurrentThreadId(), ThemePopup, 0);
        } else if (hwnd && (object == OBJID_WINDOW || object == OBJID_CLIENT
                || object == OBJID_MENU) && child == CHILDID_SELF) {
            ThemePopup(hwnd, 0);
        }
    }

    inline static thread_local std::map<HMENU, Colours> s_menus;
    inline static thread_local HWINEVENTHOOK s_hook = nullptr;
    inline static thread_local HWINEVENTHOOK s_popupHook = nullptr;
};

// wxMenuItem's themed drawing calls GetThemeSysColor for disabled text
// and selected backgrounds, bypassing wxDarkModeSettings. Override its virtual
// colour resolver, retaining native item layout, icons, shortcuts and commands.
class mmPaletteMenuItem : public wxMenuItem
{
public:
    using wxMenuItem::wxMenuItem;

    void SetMenuPalette(const mmComboBoxPalette& palette)
    {
        m_active = palette.UsesSelectionPalette();
        if (!m_active)
            return;
        m_background = palette.PaletteFieldColour();
        m_foreground = palette.PaletteTextColour();
        m_selected = palette.PaletteSelectionColour();
        m_hover = palette.PaletteHoverColour();
    }

protected:
    void GetColourToUse(wxODStatus status, wxColour& foreground, wxColour& background) const override
    {
        if (!m_active) {
            wxMenuItem::GetColourToUse(status, foreground, background);
            return;
        }
        const bool disabled = status & wxODDisabled;
        const bool selected = status & wxODSelected;
        background = selected ? (disabled ? m_hover : m_selected) : m_background;
        foreground = disabled ? DisabledText(background) : m_foreground;
    }

private:
    static double Luminance(const wxColour& colour)
    {
        const auto channel = [](unsigned char value) {
            const double n = value / 255.0;
            return n <= 0.04045 ? n / 12.92 : std::pow((n + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(colour.Red()) + 0.7152 * channel(colour.Green())
            + 0.0722 * channel(colour.Blue());
    }

    wxColour DisabledText(const wxColour& background) const
    {
        // Keep unavailable commands visually muted, but ensure 4.5:1
        // contrast on both the normal and the hovered menu background.
        const double bg = Luminance(background);
        for (int mute = 35; mute >= 0; mute -= 5) {
            const auto mix = [mute](int a, int b) {
                return (a * (100 - mute) + b * mute) / 100;
            };
            const wxColour candidate(mix(m_foreground.Red(), background.Red()),
                mix(m_foreground.Green(), background.Green()),
                mix(m_foreground.Blue(), background.Blue()));
            const double fg = Luminance(candidate);
            if ((wxMax(fg, bg) + 0.05) / (wxMin(fg, bg) + 0.05) >= 4.5)
                return candidate;
        }
        return m_foreground;
    }

    bool m_active = false;
    wxColour m_background, m_foreground, m_selected, m_hover;
};

// Separators keep wxWidgets' native measurement
// and actual separator kind (non-selectable, no command ID).
class mmPaletteMenuSeparator : public wxMenuItem
{
public:
    mmPaletteMenuSeparator(wxMenu* menu, const mmComboBoxPalette& palette)
        : wxMenuItem(menu, wxID_SEPARATOR), m_line(palette.FrameColour(true, false, !palette.UsesSelectionPalette()))
    {
        SetBackgroundColour(palette.PaletteFieldColour());
        SetTextColour(palette.PaletteTextColour());
    }

    bool OnDrawItem(wxDC& dc, const wxRect& rect, wxODAction, wxODStatus) override
    {
        if (rect.width <= 0 || rect.height <= 0)
            return true;
        wxDCPenChanger pen(dc, *wxTRANSPARENT_PEN);
        wxDCBrushChanger brush(dc, wxBrush(GetBackgroundColour()));
        dc.DrawRectangle(rect);
        // Keep a subtle single rule, inset from the popup edges.
        const int inset = wxMin(6, rect.width / 4);
        dc.SetPen(wxPen(m_line, 1));
        const int y = rect.y + rect.height / 2;
        dc.DrawLine(rect.x + inset, y, rect.x + rect.width - inset, y);
        return true;
    }

private:
    wxColour m_line;
};

class mmPaletteMenu : public wxMenu
{
public:
    mmPaletteMenu()
    {
        if (!m_palette.UsesComboPalette())
            return;
        // Set only this popup's native client background, not global system
        // colours, the main menu bar, or unrelated native menus.
        const auto menu = reinterpret_cast<HMENU>(GetHMenu());
        MENUINFO info{};
        info.cbSize = sizeof(info);
        info.fMask = MIM_BACKGROUND;
        if (!menu || !::GetMenuInfo(menu, &info))
            return;
        const auto colour = m_palette.PaletteFieldColour();
        m_background = ::CreateSolidBrush(RGB(colour.Red(), colour.Green(), colour.Blue()));
        if (!m_background)
            return;
        m_previousBackground = info.hbrBack;
        info.hbrBack = m_background;
        if (!::SetMenuInfo(menu, &info)) {
            ::DeleteObject(m_background);
            m_background = nullptr;
        } else {
            mmPalettePopupChrome::Add(menu, mmNativePalette::RGBColour(
                m_palette.FrameColour(true, false, false)),
                mmNativePalette::RGBColour(m_palette.PaletteFieldColour()),
                m_palette.UsesSelectionPalette());
            m_registeredMenu = menu;
        }
    }

    ~mmPaletteMenu() override
    {
        mmPalettePopupChrome::Remove(m_registeredMenu);
        if (!m_background)
            return;
        // wxMenu destroys its handle in the base destructor (or its parent
        // menu may have destroyed it already). Detach our brush before freeing
        // it, without overwriting a background changed by another owner.
        const auto menu = reinterpret_cast<HMENU>(GetHMenu());
        if (menu && ::IsMenu(menu)) {
            MENUINFO info{};
            info.cbSize = sizeof(info);
            info.fMask = MIM_BACKGROUND;
            if (!::GetMenuInfo(menu, &info))
                return; // Cannot safely release a possibly referenced brush.
            if (info.hbrBack == m_background) {
                info.hbrBack = m_previousBackground;
                if (!::SetMenuInfo(menu, &info))
                    return;
            }
        }
        ::DeleteObject(m_background);
    }

    using wxMenu::Append;
    using wxMenu::Insert;
    using wxMenu::Prepend;

    // wxMenu's convenience factories are non-virtual. Construct our own
    // item at the factory boundary; never replace an item passed by a caller.
    wxMenuItem* Append(int id, const wxString& text = wxEmptyString,
        const wxString& help = wxEmptyString, wxItemKind kind = wxITEM_NORMAL)
    {
        if (!m_palette.UsesSelectionPalette())
            return wxMenu::Append(id, text, help, kind);
        if (id == wxID_SEPARATOR)
            return AppendPaletteSeparator();
        return wxMenu::Append(new mmPaletteMenuItem(this, id, text, help, kind));
    }

    wxMenuItem* AppendCheckItem(int id, const wxString& text, const wxString& help = wxEmptyString)
    {
        return Append(id, text, help, wxITEM_CHECK);
    }

    wxMenuItem* AppendRadioItem(int id, const wxString& text, const wxString& help = wxEmptyString)
    {
        return Append(id, text, help, wxITEM_RADIO);
    }

    wxMenuItem* AppendSubMenu(wxMenu* submenu, const wxString& text, const wxString& help = wxEmptyString)
    {
        if (!m_palette.UsesSelectionPalette())
            return wxMenu::AppendSubMenu(submenu, text, help);
        return wxMenu::Append(new mmPaletteMenuItem(this, wxID_ANY, text, help, wxITEM_NORMAL, submenu));
    }

    // Existing MMEX call sites also use the legacy Append(id, text, submenu).
    wxMenuItem* Append(int id, const wxString& text, wxMenu* submenu, const wxString& help = wxEmptyString)
    {
        if (!m_palette.UsesSelectionPalette())
            return wxMenu::Append(id, text, submenu, help);
        return wxMenu::Append(new mmPaletteMenuItem(this, id, text, help, wxITEM_NORMAL, submenu));
    }

    wxMenuItem* AppendSeparator() { return AppendPaletteSeparator(); }

    wxMenuItem* AppendPaletteSeparator()
    {
        if (!m_palette.UsesComboPalette())
            return wxMenu::AppendSeparator();
        return Append(new mmPaletteMenuSeparator(this, m_palette));
    }

protected:
    wxMenuItem* DoAppend(wxMenuItem* item) override
    {
        ApplyPalette(item);
        return wxMenu::DoAppend(item);
    }

    wxMenuItem* DoInsert(size_t pos, wxMenuItem* item) override
    {
        ApplyPalette(item);
        return wxMenu::DoInsert(pos, item);
    }

private:
    void ApplyPalette(wxMenuItem* item)
    {
        if (!item || !m_palette.UsesComboPalette())
            return;
        // A pre-coloured entry may represent a transaction colour, not chrome.
        if (item->GetBackgroundColour().IsOk() || item->GetTextColour().IsOk())
            return;
        if (auto* paletteItem = dynamic_cast<mmPaletteMenuItem*>(item))
            paletteItem->SetMenuPalette(m_palette);
        item->SetBackgroundColour(m_palette.PaletteFieldColour());
        item->SetTextColour(m_palette.PaletteTextColour());
#ifdef wxHAS_SVG
        // A custom checked bitmap avoids wxWidgets' grey native
        // check background, while keeping the real checked/radio state.
        // Leave application-provided menu icons/swatches untouched.
        if (item->IsCheckable() && !item->GetBitmap(true).IsOk()
            && !item->GetBitmap(false).IsOk()) {
            const wxSize size(14, 14);
            const auto checked = wxBitmapBundle::FromSVG(item->IsRadio()
                ? "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'><circle cx='8' cy='8' r='3.7' fill='white'/></svg>"
                : "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'><path d='M3 8l3.2 3.2L13 4.5' fill='none' stroke='white' stroke-width='2.3' stroke-linecap='round' stroke-linejoin='round'/></svg>",
                size);
            if (checked.IsOk())
                item->SetBitmaps(checked);
        }
#endif
    }

    mmComboBoxPalette m_palette{true, false, true};
    HBRUSH m_background = nullptr;
    HBRUSH m_previousBackground = nullptr;
    HMENU m_registeredMenu = nullptr;
};
#else
using mmPaletteMenu = wxMenu;
using mmPaletteMenuItem = wxMenuItem;
#endif

// Explicitly create only the separator as a palette item: don't replace an
// existing wxMenuItem behind the caller's back or alter any command item.
inline wxMenuItem* mmAppendMenuSeparator(wxMenu* menu)
{
#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0) && wxUSE_OWNER_DRAWN
    if (auto* paletteMenu = dynamic_cast<mmPaletteMenu*>(menu))
        return paletteMenu->AppendPaletteSeparator();
#endif
    return menu->AppendSeparator();
}

inline wxMenuItem* mmAppendMenuSeparator(wxMenu& menu)
{
    return mmAppendMenuSeparator(&menu);
}
