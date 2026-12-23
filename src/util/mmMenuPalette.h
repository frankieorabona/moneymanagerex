#pragma once

#include <wx/menu.h>
#include "mmComboBoxPalette.h"

// Apply colours before insertion, so wxWidgets itself sets up owner-drawn
// items, shared margins, accelerators, check marks and radio groups. Do not
// replace the HMENU or intercept any menu command. Explicit swatches win.
#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0) && wxUSE_OWNER_DRAWN
#include <wx/dc.h>
#include <wx/msw/wrapwin.h>

// Only separators need different drawing. Keep wxWidgets' native measurement
// and actual separator kind (non-selectable, no command ID).
class mmPaletteMenuSeparator : public wxMenuItem
{
public:
    mmPaletteMenuSeparator(wxMenu* menu, const mmComboBoxPalette& palette)
        : wxMenuItem(menu, wxID_SEPARATOR), m_line(palette.FrameColour(true, false, true))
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
        }
    }

    ~mmPaletteMenu() override
    {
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
        item->SetBackgroundColour(m_palette.PaletteFieldColour());
        item->SetTextColour(m_palette.PaletteTextColour());
    }

    mmComboBoxPalette m_palette{true, false, true};
    HBRUSH m_background = nullptr;
    HBRUSH m_previousBackground = nullptr;
};
#else
using mmPaletteMenu = wxMenu;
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
