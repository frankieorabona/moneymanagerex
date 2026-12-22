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
#include <wx/msw/dc.h>
#include <wx/toplevel.h>

class mmActionPalette
{
public:
    virtual ~mmActionPalette() = default;
    bool UsesActionPalette() const { return m_actionControlPalette.UsesComboPalette(); }
    virtual void ApplyActionPalette() = 0;

protected:
    mmComboBoxPalette m_actionControlPalette{true, false, true};
};

// This renderer is intentionally limited to the simple, explicitly selected
// transaction buttons. The HWND, events, text, accessibility, DPI sizing,
// accelerator handling and bitmap bundles still belong to wxAnyButton.
inline bool mmDrawTransactionActionButton(wxAnyButton& button,
    const mmComboBoxPalette& palette, WXDRAWITEMSTRUCT* item)
{
    if (!palette.UsesComboPalette() || !item || button.HasFlag(wxBORDER_NONE)
        || button.GetLayoutDirection() == wxLayout_RightToLeft
        || (button.GetWindowStyleFlag() & (wxBU_LEFT | wxBU_RIGHT | wxBU_TOP | wxBU_BOTTOM)))
        return false;

    const auto* d = reinterpret_cast<const DRAWITEMSTRUCT*>(item);
    const int width = d->rcItem.right - d->rcItem.left;
    const int height = d->rcItem.bottom - d->rcItem.top;
    if (!d->hDC || width < button.FromDIP(12) || height < button.FromDIP(12))
        return false;

    const wxString label = button.HasFlag(wxBU_NOTEXT) ? wxString() : button.GetLabel();
    if (label.Find('\n') != wxNOT_FOUND || label.Find('\r') != wxNOT_FOUND)
        return false;

    const bool enabled = button.IsEnabled() && !(d->itemState & ODS_DISABLED);
    const bool pushed = enabled && ((d->itemState & ODS_SELECTED)
        || (::SendMessageW(button.GetHWND(), BM_GETSTATE, 0, 0) & BST_PUSHED));
    POINT cursor{};
    const bool hot = enabled && ((d->itemState & ODS_HOTLIGHT)
        || (::GetCursorPos(&cursor) && ::WindowFromPoint(cursor) == button.GetHWND()));
    const bool focus = enabled && (d->itemState & ODS_FOCUS)
        && !(d->itemState & ODS_NOFOCUSRECT);
    const auto* top = dynamic_cast<wxTopLevelWindow*>(wxGetTopLevelParent(&button));
    const bool isDefault = enabled && ((d->itemState & ODS_DEFAULT)
        || (top && top->GetDefaultItem() == &button));

    wxBitmap bitmap = !enabled ? button.GetBitmapDisabled()
        : pushed ? button.GetBitmapPressed()
        : hot ? button.GetBitmapCurrent()
        : focus ? button.GetBitmapFocus() : button.GetBitmap();
    if (!bitmap.IsOk())
        bitmap = button.GetBitmap();

    // Preserve native margins and the existing left-aligned bitmap position
    // of the Notes buttons. All other scoped bitmap buttons have no label.
    wxRect content(d->rcItem.left, d->rcItem.top, width, height);
    content.Deflate(button.FromDIP(label.empty() ? 1 : 3),
        button.FromDIP(label.empty() ? 1 : 2));
    wxPoint bitmapPos;
    if (bitmap.IsOk()) {
        const int bw = bitmap.GetWidth(), bh = bitmap.GetHeight();
        if (bw > content.width || bh > content.height)
            return false;
        bitmapPos = wxPoint(content.x + (content.width - bw) / 2,
            content.y + (content.height - bh) / 2);
        if (!label.empty()) {
            const int margin = wxMax(0, button.GetBitmapMargins().x);
            bitmapPos.x = content.x + margin;
            const int occupied = bw + 2 * margin;
            if (content.width <= occupied)
                return false;
            content.x += occupied;
            content.width -= occupied;
        }
    }

    const wxColour background = !enabled ? palette.PaletteFieldColour(false)
        : pushed ? palette.PaletteFieldColour()
        : hot ? palette.PaletteSelectionColour() : palette.PaletteButtonColour();
    wxColour frame = palette.FrameColour(enabled, focus || isDefault, hot || pushed);
    // Keep an ordinary border visible against the button fill without the
    // glaring native gray. Use the existing theme colors, not fixed RGB.
    if (enabled && !focus && !isDefault && !hot && !pushed) {
        const wxColour fg = palette.PaletteTextColour();
        frame = wxColour((85 * frame.Red() + 15 * fg.Red()) / 100,
            (85 * frame.Green() + 15 * fg.Green()) / 100,
            (85 * frame.Blue() + 15 * fg.Blue()) / 100);
    }

    const int dcState = ::SaveDC(d->hDC);
    if (!dcState)
        return false;
    {
        wxDCTemp dc((WXHDC)d->hDC);
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(palette.PalettePopupColour()));
        dc.DrawRectangle(d->rcItem.left, d->rcItem.top, width, height);
        dc.SetPen(wxPen(frame, wxMax(1, button.FromDIP(focus ? 2 : 1))));
        dc.SetBrush(wxBrush(background));
        dc.DrawRoundedRectangle(d->rcItem.left, d->rcItem.top, width, height,
            button.FromDIP(3));

        if (bitmap.IsOk())
            dc.DrawBitmap(bitmap, bitmapPos, true);
        if (!label.empty()) {
            dc.SetFont(button.GetFont());
            const wxColour fg = palette.PaletteTextColour(enabled);
            ::SetTextColor(d->hDC, RGB(fg.Red(), fg.Green(), fg.Blue()));
            ::SetBkMode(d->hDC, TRANSPARENT);
            RECT rect{content.x, content.y, content.x + content.width,
                content.y + content.height};
            UINT flags = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
            if (d->itemState & ODS_NOACCEL)
                flags |= DT_HIDEPREFIX;
            ::DrawTextW(d->hDC, label.wc_str(), static_cast<int>(label.length()),
                &rect, flags);
        }
    }
    ::RestoreDC(d->hDC, dcState);
    return true;
}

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
#if wxUSE_MARKUP
        if (this->m_markupText)
            return Control::MSWOnDraw(item);
#endif
        // Draw the background, frame and simple contents in one pass. Never
        // stack our frame over the native border. Fall back for unusual styles.
        if (mmDrawTransactionActionButton(*this, m_actionControlPalette, item))
            return true;
        return Control::MSWOnDraw(item);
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
