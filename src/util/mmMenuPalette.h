#pragma once

#include <wx/menu.h>
#include "mmComboBoxPalette.h"

// Apply colours before insertion, so wxWidgets itself sets up owner-drawn
// items, shared margins, accelerators, check marks and radio groups. Do not
// replace the HMENU or intercept any menu command. Explicit swatches win.
#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0) && wxUSE_OWNER_DRAWN
class mmPaletteMenu : public wxMenu
{
public:
    using wxMenu::wxMenu;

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
};
#else
using mmPaletteMenu = wxMenu;
#endif
