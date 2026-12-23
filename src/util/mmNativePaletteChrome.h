#pragma once

#include "mmComboBoxPalette.h"

// Scoped, presentation-only Windows chrome. Never replace a native control
// or intercept its input, scroll commands, focus or accessibility.
#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0)
#include <wx/msw/wrapwin.h>
#include <commctrl.h>
#include <oleacc.h>
#include <memory>

namespace mmNativePalette
{
inline COLORREF RGBColour(const wxColour& colour)
{
    return RGB(colour.Red(), colour.Green(), colour.Blue());
}

inline void Fill(HDC dc, const RECT& rect, COLORREF colour)
{
    ::SetDCBrushColor(dc, colour);
    ::FillRect(dc, &rect, reinterpret_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
}

// DWM can decline these preferences (e.g. on older Windows or a native
// popup that isn't composed). Do not clip the window or remove its style.
inline void RequestRoundedPopup(HWND hwnd)
{
    const HMODULE dwm = ::LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dwm)
        return;
    using SetAttribute = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    const auto set = reinterpret_cast<SetAttribute>(::GetProcAddress(dwm, "DwmSetWindowAttribute"));
    if (set) {
        // DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_ROUNDSMALL = 3;
        // DWMWA_BORDER_COLOR = 34, DWMWA_COLOR_NONE = 0xFFFFFFFE.
        // Numeric values keep this build compatible with older SDK headers.
        const DWORD corners = 3;
        const COLORREF noBorder = 0xFFFFFFFE;
        set(hwnd, 33, &corners, sizeof(corners));
        set(hwnd, 34, &noBorder, sizeof(noBorder));
    }
    ::FreeLibrary(dwm);
}

struct ScrollColours
{
    COLORREF track, thumb, hot, text, disabled;
};

inline bool ScrollRect(HWND hwnd, LONG object, bool vertical, SCROLLBARINFO& info,
    RECT& rect)
{
    info = {};
    info.cbSize = sizeof(info);
    if (!::GetScrollBarInfo(hwnd, object, &info)
        || (info.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)))
        return false;

    RECT window{}, client{}, overlap{};
    POINT origin{};
    if (!::GetWindowRect(hwnd, &window) || !::GetClientRect(hwnd, &client)
        || !::ClientToScreen(hwnd, &origin))
        return false;
    ::OffsetRect(&client, origin.x, origin.y);

    const RECT& screen = info.rcScrollBar;
    // Some controls implement their own client-area scrollbars. Never cover
    // those or any other content. Accept only a genuine non-client scrollbar.
    if (::IsRectEmpty(&screen) || screen.left < window.left || screen.top < window.top
        || screen.right > window.right || screen.bottom > window.bottom
        || ::IntersectRect(&overlap, &client, &screen))
        return false;
    rect = screen;
    ::OffsetRect(&rect, -window.left, -window.top);
    const LONG length = vertical ? rect.bottom - rect.top : rect.right - rect.left;
    const LONG width = vertical ? rect.right - rect.left : rect.bottom - rect.top;
    return width >= 6 && info.dxyLineButton > 0 && length >= info.dxyLineButton * 2;
}

inline void DrawScrollbar(HWND hwnd, HDC dc, const ScrollColours& colour, bool vertical)
{
    SCROLLBARINFO info{};
    RECT rect{};
    if (!ScrollRect(hwnd, vertical ? OBJID_VSCROLL : OBJID_HSCROLL, vertical, info, rect))
        return;
    const int saved = ::SaveDC(dc);
    if (!saved)
        return;
    ::IntersectClipRect(dc, rect.left, rect.top, rect.right, rect.bottom);
    Fill(dc, rect, colour.track);

    const LONG length = vertical ? rect.bottom - rect.top : rect.right - rect.left;
    const LONG width = vertical ? rect.right - rect.left : rect.bottom - rect.top;
    const LONG end = info.dxyLineButton;
    const LONG startThumb = info.xyThumbTop, endThumb = info.xyThumbBottom;
    const bool disabled = !::IsWindowEnabled(hwnd) || (info.rgstate[0] & STATE_SYSTEM_UNAVAILABLE);
    const auto active = [](DWORD state) {
        return (state & (STATE_SYSTEM_PRESSED | STATE_SYSTEM_HOTTRACKED)) != 0;
    };
    if (!disabled && startThumb >= end && endThumb <= length - end && endThumb > startThumb
        && !(info.rgstate[3] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE))) {
        RECT thumb = rect;
        if (vertical) {
            thumb.top += startThumb;
            thumb.bottom = rect.top + endThumb;
            ::InflateRect(&thumb, -wxMax(1L, width / 5), 0);
        } else {
            thumb.left += startThumb;
            thumb.right = rect.left + endThumb;
            ::InflateRect(&thumb, 0, -wxMax(1L, width / 5));
        }
        if (!::IsRectEmpty(&thumb)) {
            const COLORREF shade = active(info.rgstate[3]) ? colour.hot : colour.thumb;
            ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
            ::SelectObject(dc, ::GetStockObject(DC_PEN));
            ::SetDCBrushColor(dc, shade);
            ::SetDCPenColor(dc, shade);
            const int diameter = wxMax(2L, width / 2);
            ::RoundRect(dc, thumb.left, thumb.top, thumb.right, thumb.bottom, diameter, diameter);
        }
    }

    // Keep native end-button positions and disabled state visually apparent.
    for (int last = 0; last < 2; ++last) {
        RECT button = rect;
        if (vertical) {
            if (last) button.top = button.bottom - end;
            else button.bottom = button.top + end;
        } else {
            if (last) button.left = button.right - end;
            else button.right = button.left + end;
        }
        const DWORD state = info.rgstate[last ? 5 : 1];
        const bool available = !disabled && !(state & STATE_SYSTEM_UNAVAILABLE);
        if (available && active(state))
            Fill(dc, button, colour.thumb);
        const LONG x = (button.left + button.right) / 2;
        const LONG y = (button.top + button.bottom) / 2;
        const LONG r = wxMax(1L, wxMin(width, end) / 4);
        const LONG d = last ? 1 : -1;
        const COLORREF line = available ? colour.text : colour.disabled;
        ::SelectObject(dc, ::GetStockObject(DC_PEN));
        ::SetDCPenColor(dc, line);
        if (vertical) {
            ::MoveToEx(dc, x-r, y-d*r/2, nullptr);
            ::LineTo(dc, x, y+d*r/2);
            ::LineTo(dc, x+r, y-d*r/2);
        } else {
            ::MoveToEx(dc, x-d*r/2, y-r, nullptr);
            ::LineTo(dc, x+d*r/2, y);
            ::LineTo(dc, x-d*r/2, y+r);
        }
    }
    ::RestoreDC(dc, saved);
}

inline LRESULT CALLBACK ScrollbarProc(HWND hwnd, UINT msg, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, ScrollbarProc, id);
        delete reinterpret_cast<ScrollColours*>(data);
        return ::DefSubclassProc(hwnd, msg, wParam, lParam);
    }

    const bool paint = msg == WM_NCPAINT || msg == WM_PAINT || msg == WM_HSCROLL
        || msg == WM_VSCROLL || msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL
        || msg == WM_NCMOUSEMOVE || msg == WM_NCLBUTTONUP || msg == WM_KEYUP
        || msg == WM_SIZE || msg == WM_ENABLE;
    if (!paint)
        return ::DefSubclassProc(hwnd, msg, wParam, lParam);
    const ScrollColours colour = *reinterpret_cast<const ScrollColours*>(data);
    const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);

    DWORD_PTR current{};
    if (!::IsWindow(hwnd) || !::IsWindowVisible(hwnd)
        || !::GetWindowSubclass(hwnd, ScrollbarProc, id, &current) || current != data)
        return result;
    const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (!(style & (WS_VSCROLL | WS_HSCROLL)) || (::GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))
        return result;
    if (HDC dc = ::GetWindowDC(hwnd)) {
        if (style & WS_VSCROLL) DrawScrollbar(hwnd, dc, colour, true);
        if (style & WS_HSCROLL) DrawScrollbar(hwnd, dc, colour, false);
        ::ReleaseDC(hwnd, dc);
    }
    return result;
}

inline void ApplyScrollbars(wxWindow& window, const mmComboBoxPalette& palette)
{
    if (!palette.UsesComboPalette())
        return;
    const HWND hwnd = window.GetHWND();
    DWORD_PTR existing{};
    if (!hwnd || ::GetWindowSubclass(hwnd, ScrollbarProc, 1, &existing))
        return;
    auto colours = std::make_unique<ScrollColours>(ScrollColours{
        RGBColour(palette.PalettePopupColour()),
        RGBColour(palette.FrameColour(true, false, true)),
        RGBColour(palette.FrameColour(true, true, false)),
        RGBColour(palette.PaletteTextColour()),
        RGBColour(palette.PaletteTextColour(false))
    });
    if (::SetWindowSubclass(hwnd, ScrollbarProc, 1, reinterpret_cast<DWORD_PTR>(colours.get())))
        colours.release();
}
}
#endif
