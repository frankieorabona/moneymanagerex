// Experimental, per-control action palette. The native controls keep their
// existing IDs, focus, accessibility, events and command handling.
#pragma once

#include "mmComboBoxPalette.h"
#include <wx/button.h>
#include <wx/bmpbuttn.h>
#include <wx/checkbox.h>
#include <wx/spinbutt.h>
#include <wx/utils.h>
#include <memory>
#include <utility>
#include <type_traits>

#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0)
#include <wx/msw/wrapwin.h>
#include <wx/dcbuffer.h>
#include <wx/renderer.h>

class mmActionPalette
{
public:
    virtual ~mmActionPalette() = default;
    bool UsesActionPalette() const { return m_actionControlPalette.UsesComboPalette(); }
    virtual void ApplyActionPalette() = 0;

protected:
    mmComboBoxPalette m_actionControlPalette{true, false, true};
};

template<class Control>
class mmPaletteActionButton : public Control, public mmActionPalette
{
public:
    void ApplyActionPalette() override
    {
        this->SetBackgroundColour(m_actionControlPalette.PaletteButtonColour());
        this->SetForegroundColour(m_actionControlPalette.PaletteTextColour());
        this->MakeOwnerDrawn();
        this->Refresh();
    }

protected:
    bool MSWOnDraw(WXDRAWITEMSTRUCT* item) override
    {
        // Leave the native wxWidgets content renderer in charge of text,
        // accelerator cues, disabled bitmaps, layout, and keyboard focus.
        const bool drawn = Control::MSWOnDraw(item);
        if (!drawn || !UsesActionPalette() || this->HasFlag(wxBORDER_NONE))
            return drawn;
        const auto* d = reinterpret_cast<const DRAWITEMSTRUCT*>(item);
        const bool enabled = this->IsEnabled() && !(d->itemState & ODS_DISABLED);
        const bool focused = (d->itemState & (ODS_FOCUS | ODS_DEFAULT)) != 0;
        POINT cursor{};
        const bool hot = (d->itemState & (ODS_HOTLIGHT | ODS_SELECTED)) != 0
            || (::GetCursorPos(&cursor) && ::WindowFromPoint(cursor) == this->GetHWND());
        const wxColour colour = m_actionControlPalette.FrameColour(enabled, focused, hot);
        if (HBRUSH brush = ::CreateSolidBrush(RGB(colour.Red(), colour.Green(), colour.Blue()))) {
            ::FrameRect(d->hDC, &d->rcItem, brush);
            ::DeleteObject(brush);
        }
        return drawn;
    }
};

class mmPaletteCheckBox : public wxCheckBox, public mmActionPalette
{
public:
    void ApplyActionPalette() override
    {
        SetBackgroundColour(m_actionControlPalette.PalettePopupColour());
        SetForegroundColour(m_actionControlPalette.PaletteTextColour());
        Refresh();
    }

protected:
    void MSWDrawButtonBitmap(wxDC& dc, const wxRect& rect, int flags) override
    {
        if (!UsesActionPalette() || rect.width < 5 || rect.height < 5) {
            wxCheckBox::MSWDrawButtonBitmap(dc, rect, flags);
            return;
        }
        const bool enabled = IsEnabled() && !(flags & wxCONTROL_DISABLED);
        const bool selected = (flags & (wxCONTROL_CHECKED | wxCONTROL_UNDETERMINED)) != 0;
        const bool hot = (flags & (wxCONTROL_CURRENT | wxCONTROL_PRESSED)) != 0;
        const wxPen oldPen = dc.GetPen();
        const wxBrush oldBrush = dc.GetBrush();
        dc.SetPen(wxPen(m_actionControlPalette.FrameColour(enabled, HasFocus(), hot)));
        dc.SetBrush(wxBrush(enabled && selected ? m_actionControlPalette.PaletteSelectionColour()
                                               : m_actionControlPalette.PaletteFieldColour(enabled)));
        dc.DrawRectangle(rect);
        if (selected) {
            dc.SetPen(wxPen(m_actionControlPalette.PaletteTextColour(enabled), wxMax(1, FromDIP(2))));
            const int x = rect.x, y = rect.y, w = rect.width, h = rect.height;
            if (flags & wxCONTROL_UNDETERMINED) {
                dc.DrawLine(x + w / 4, y + h / 2, x + 3 * w / 4, y + h / 2);
            } else {
                const wxPoint points[] = {
                    {x + w / 5, y + h / 2},
                    {x + 2 * w / 5, y + 3 * h / 4},
                    {x + 4 * w / 5, y + h / 4}
                };
                dc.DrawLines(3, points);
            }
        }
        dc.SetPen(oldPen);
        dc.SetBrush(oldBrush);
    }
};

// The wxSpinButton's own native events still implement date arithmetic,
// autorepeat, capture and keyboard handling. Only replace its paint handler.
class mmPaletteDateSpin : public wxSpinButton, public mmActionPalette
{
public:
    void ApplyActionPalette() override
    {
        if (!m_bound) {
            Bind(wxEVT_PAINT, &mmPaletteDateSpin::OnPalettePaint, this);
            Bind(wxEVT_ENTER_WINDOW, &mmPaletteDateSpin::OnMouseState, this);
            Bind(wxEVT_LEAVE_WINDOW, &mmPaletteDateSpin::OnMouseState, this);
            Bind(wxEVT_MOTION, &mmPaletteDateSpin::OnMouseState, this);
            Bind(wxEVT_LEFT_DOWN, &mmPaletteDateSpin::OnMouseState, this);
            Bind(wxEVT_LEFT_UP, &mmPaletteDateSpin::OnMouseState, this);
            m_bound = true;
        }
        Refresh(false);
    }

protected:
    WXLRESULT MSWWindowProc(WXUINT msg, WXWPARAM wParam, WXLPARAM lParam) override
    {
        if (m_bound && (msg == WM_CAPTURECHANGED || msg == WM_ENABLE || msg == WM_CANCELMODE))
            Refresh(false);
        return wxSpinButton::MSWWindowProc(msg, wParam, lParam);
    }

private:
    bool m_bound = false;
    void OnMouseState(wxMouseEvent& event)
    {
        Refresh(false);
        event.Skip();
    }

    void OnPalettePaint(wxPaintEvent&)
    {
        wxBufferedPaintDC dc(this);
        const wxSize size = GetClientSize();
        const wxPoint mouse = ScreenToClient(wxGetMousePosition());
        const bool enabled = IsEnabled();
        dc.SetBackground(wxBrush(m_actionControlPalette.PalettePopupColour()));
        dc.Clear();
        for (int i = 0; i < 2; ++i) {
            const int top = i * size.y / 2;
            const wxRect rect(0, top, size.x, (i + 1) * size.y / 2 - top);
            if (rect.width < 4 || rect.height < 4)
                continue;
            const bool hot = enabled && rect.Contains(mouse);
            const bool pressed = hot && (::GetCapture() == GetHWND())
                && (::GetKeyState(VK_LBUTTON) & 0x8000);
            dc.SetPen(wxPen(m_actionControlPalette.FrameColour(enabled, false, hot)));
            dc.SetBrush(wxBrush(!enabled ? m_actionControlPalette.PaletteFieldColour(false)
                : pressed ? m_actionControlPalette.PaletteFieldColour() : hot ? m_actionControlPalette.PaletteSelectionColour() : m_actionControlPalette.PaletteButtonColour()));
            dc.DrawRectangle(rect);
            const wxColour fg = m_actionControlPalette.PaletteTextColour(enabled);
            dc.SetPen(wxPen(fg));
            dc.SetBrush(wxBrush(fg));
            const int x = rect.x + rect.width / 2, y = rect.y + rect.height / 2;
            const int half = wxMax(1, wxMin(rect.width, rect.height) / 4);
            const wxPoint arrow[] = {{x - half, y + (i == 0 ? half / 2 : -half / 2)},
                {x + half, y + (i == 0 ? half / 2 : -half / 2)},
                {x, y + (i == 0 ? -half : half)}};
            dc.DrawPolygon(3, arrow);
        }
    }
};
#endif

template<class Control, class... Args>
Control* mmCreateActionControl(Args&&... args)
{
#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0)
    using Palette = std::conditional_t<std::is_same_v<Control, wxCheckBox>, mmPaletteCheckBox,
        std::conditional_t<std::is_same_v<Control, wxSpinButton>, mmPaletteDateSpin,
                          mmPaletteActionButton<Control>>>;
    auto control = std::make_unique<Palette>();
    if (control->UsesActionPalette() && control->Create(std::forward<Args>(args)...)) {
        control->ApplyActionPalette();
        return control.release();
    }
#endif
    // Preserve the original native control class for all non-opt-in themes,
    // old wxWidgets versions, other platforms and incomplete palettes.
    return new Control(std::forward<Args>(args)...);
}
