// Experimental palette rendering for native combo boxes.
// The native wxChoice/wxComboBox classes still own items, selection, editing,
// events and keyboard handling. Only explicitly opted-in controls use this.
#pragma once

#include <wx/choice.h>
#include <wx/combobox.h>
#include <wx/colour.h>

class mmComboBoxPalette
{
public:
    explicit mmComboBoxPalette(bool requested);
    virtual ~mmComboBoxPalette() = default;

    bool UsesComboPalette() const { return m_enabled; }
    void ApplyComboPalette(wxWindow& control) const;

protected:
#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0)
    WXDWORD PaletteStyle(WXDWORD style) const;
    bool DrawPaletteItem(wxChoice& control, WXDRAWITEMSTRUCT* item) const;
    bool MeasurePaletteItem(wxChoice& control, WXMEASUREITEMSTRUCT* item) const;
    bool HandlePaletteMessage(wxChoice& control, WXUINT msg, WXWPARAM wParam,
        WXLPARAM lParam, WXLRESULT& result) const;
    bool PaintsPaletteButton(WXUINT msg) const;
    void PaintPaletteButton(wxChoice& control, WXUINT msg, WXWPARAM wParam) const;
#endif

private:
    bool m_enabled = false;
    wxColour m_field, m_text, m_popup, m_selected, m_button, m_border,
        m_disabled, m_disabledText;
};

// Using the native base classes also preserves their distinct event contracts
// (wxEVT_CHOICE versus wxEVT_COMBOBOX), item data and native autocomplete.
template<class Control>
class mmPaletteCombo : public Control, public mmComboBoxPalette
{
public:
    explicit mmPaletteCombo(bool requested)
        : Control(), mmComboBoxPalette(requested) {}

#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0)
protected:
    WXDWORD MSWGetStyle(long style, WXDWORD* exstyle) const override
    {
        return PaletteStyle(Control::MSWGetStyle(style, exstyle));
    }

    bool MSWOnDraw(WXDRAWITEMSTRUCT* item) override
    {
        return UsesComboPalette() ? DrawPaletteItem(*this, item)
                                  : Control::MSWOnDraw(item);
    }

    bool MSWOnMeasure(WXMEASUREITEMSTRUCT* item) override
    {
        if (UsesComboPalette() && MeasurePaletteItem(*this, item))
            return true;
        return Control::MSWOnMeasure(item);
    }

    WXLRESULT MSWWindowProc(WXUINT msg, WXWPARAM wParam, WXLPARAM lParam) override
    {
        WXLRESULT result = 0;
        if (UsesComboPalette()
            && HandlePaletteMessage(*this, msg, wParam, lParam, result))
            return result;

        // Only paint after native paint messages; other messages can dispatch
        // application events that destroy the control.
        const bool paint = UsesComboPalette() && PaintsPaletteButton(msg);
        result = Control::MSWWindowProc(msg, wParam, lParam);
        if (paint)
            PaintPaletteButton(*this, msg, wParam);
        return result;
    }
#endif
};

// Return the existing native wxChoice unchanged unless opted in and supported.
wxChoice* mmCreatePaletteChoice(wxWindow* parent, wxWindowID id);
