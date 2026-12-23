/*******************************************************
 Copyright (C) 2014 Gabriele-V
 Copyright (C) 2015, 2016, 2020, 2022 Nikolay Akimov
 Copyright (C) 2022, 2023 Mark Whalley (mark@ipx.co.uk)
 Copyright (C) 2025 Klaus Wich

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 2 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 ********************************************************/

#include "mmDatePicker.h"
#include "mmActionPalette.h"
#include "base/_constants.h"
#include "model/PrefModel.h"

#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0)
#include <commctrl.h>
#include <uxtheme.h>

namespace
{
class mmPaletteCalendarDate : public wxDatePickerCtrl
{
public:
    bool UsesCalendarPalette() const { return m_calendarControlPalette.UsesComboPalette(); }

    bool MSWOnNotify(int idCtrl, WXLPARAM lParam, WXLPARAM* result) override
    {
        const auto* notification = reinterpret_cast<const NMHDR*>(lParam);
        if (UsesCalendarPalette() && notification && notification->code == DTN_DROPDOWN) {
            // The common control creates a new month calendar for each
            // opening. Apply colours only to that child, not the date field.
            const HWND calendar = reinterpret_cast<HWND>(
                ::SendMessageW(GetHWND(), DTM_GETMONTHCAL, 0, 0));
            if (calendar && ::IsWindow(calendar)
                && SUCCEEDED(::SetWindowTheme(calendar, L"", L""))
                && ::IsWindow(calendar)) {
                const auto setColour = [calendar](int part, const wxColour& colour) {
                    ::SendMessageW(calendar, MCM_SETCOLOR, part,
                        RGB(colour.Red(), colour.Green(), colour.Blue()));
                };
                setColour(MCSC_BACKGROUND, m_calendarControlPalette.PalettePopupColour());
                setColour(MCSC_MONTHBK, m_calendarControlPalette.PaletteFieldColour());
                setColour(MCSC_TEXT, m_calendarControlPalette.PaletteTextColour());
                setColour(MCSC_TITLEBK, m_calendarControlPalette.PaletteSelectionColour());
                setColour(MCSC_TITLETEXT, m_calendarControlPalette.PaletteTextColour());
                // Adjacent-month dates remain selectable: keep them legible.
                setColour(MCSC_TRAILINGTEXT, m_calendarControlPalette.PaletteTextColour());
                ::InvalidateRect(calendar, nullptr, TRUE);
            }
        }
        // Never consume or synthesise native date notifications.
        return wxDatePickerCtrl::MSWOnNotify(idCtrl, lParam, result);
    }

private:
    mmComboBoxPalette m_calendarControlPalette{true, false, true};
};
}
#endif

wxDatePickerCtrl* mmCreatePaletteDatePicker(wxWindow* parent, wxWindowID id,
    const wxDateTime& value, const wxPoint& pos, const wxSize& size, long style)
{
#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0)
    if (style & wxDP_DROPDOWN) {
        auto picker = std::make_unique<mmPaletteCalendarDate>();
        if (picker->UsesCalendarPalette()
            && picker->Create(parent, id, value, pos, size, style))
            return picker.release();
    }
#endif
    return new wxDatePickerCtrl(parent, id, value, pos, size, style);
}

// -- constructor

mmDatePicker::mmDatePicker(
    wxWindow* parent_win,
    wxWindowID win_id,
    wxDateTime dateTime,
    wxPoint pos,
    wxSize size,
    long style,
    bool actionRendering
) :
    wxPanel(parent_win, win_id, pos, size, style),
    m_dateTime(dateTime),
    m_actionRendering(actionRendering),
    w_parent(parent_win)
{
    if (!m_dateTime.IsValid())
        m_dateTime = wxDateTime::Now();

    wxBoxSizer* sizer = new wxBoxSizer(wxHORIZONTAL);
    SetSizer(sizer);
    w_date_picker = mmCreatePaletteDatePicker(this, win_id,
        dateTime, wxDefaultPosition, wxDefaultSize, style);
    w_date_picker->SetRange(wxDateTime(), mmDate::max().dateTime());
    setValue(m_dateTime);
    w_date_picker->Bind(wxEVT_DATE_CHANGED, &mmDatePicker::onDateChanged, this);
    sizer->Add(w_date_picker, g_flagsH);

    // Global:
    Bind(wxEVT_CHAR_HOOK, &mmDatePicker::onCharHook, this);
}

mmDatePicker::~mmDatePicker()
{
}

// -- override

bool mmDatePicker::Enable(bool state)
{
    bool response = w_date_picker->Enable(state);
    if (w_time_picker)
        w_time_picker->Enable(state);
    if (w_weekday_text)
        w_weekday_text->Enable(state);
    if (w_spin_btn)
        w_spin_btn->Enable(state);
    return response;
}

bool mmDatePicker::Show(bool state)
{
    bool response = w_date_picker->Show(state);
    if (w_time_picker) {
        w_time_picker->Show(state);
    }
    if (w_weekday_text) {
        w_weekday_text->Show(state);
    }
    if (w_spin_btn) {
        w_spin_btn->Show(state);
    }
    return response;
}

// -- methods

void mmDatePicker::setValue(const wxDateTime& dateTime)
{
    wxDateTime dt_max = mmDate::max().dateTime();
    wxDateTime dt = (dateTime <= dt_max) ? dateTime : dt_max;

    w_date_picker->SetValue(dt);

    if (w_time_picker)
        w_time_picker->SetValue(dt);

    // trigger date change event
    wxDateEvent dateEvent(this, dt, wxEVT_DATE_CHANGED);
    onDateChanged(dateEvent);
}

bool mmDatePicker::isItMyDateControl(wxObject *obj)
{
    return obj && static_cast <wxDatePickerCtrl*>(obj) == w_date_picker;
}

// Gets the full layout including spin buttons, time picker, and day of week
wxBoxSizer* mmDatePicker::mmGetLayout(bool showTimeCtrl)
{
    wxBoxSizer* date_sizer = new wxBoxSizer(wxHORIZONTAL);
    date_sizer->Add(this, g_flagsH);
#if defined(__WXMSW__) || defined(__WXGTK__)
    date_sizer->Add(this->getSpinButton(), g_flagsH);
#endif
    // If time picker is requested and turned on in Options, add it to the layout
    if (showTimeCtrl && PrefModel::instance().getUseTransDateTime()) {
        w_time_picker = new wxTimePickerCtrl(
            w_parent, GetId(), m_dateTime,
            wxDefaultPosition, wxDefaultSize
        );
        w_time_picker->Bind(wxEVT_TIME_CHANGED,
            &mmDatePicker::onDateChanged, this
        );
        date_sizer->Add(w_time_picker, g_flagsH);
    }
    date_sizer->Add(this->getTextWeek(), g_flagsH);

    return date_sizer;
}

// Adds only the time picker to the layout if "Use time" is turned on in Options
wxBoxSizer* mmDatePicker::mmGetLayoutWithTime()
{
    wxBoxSizer* date_sizer = new wxBoxSizer(wxHORIZONTAL);
    date_sizer->Add(this, g_flagsH);
    if (PrefModel::instance().getUseTransDateTime()) {
        w_time_picker = new wxTimePickerCtrl(
            w_parent, GetId(), m_dateTime,
            wxDefaultPosition, wxDefaultSize
        );
        w_time_picker->Bind(wxEVT_TIME_CHANGED,
            &mmDatePicker::onDateChanged, this
        );
        date_sizer->Add(w_time_picker, g_flagsH);
    }

    return date_sizer;
}

wxStaticText* mmDatePicker::getTextWeek()
{
    if (w_weekday_text)
        return w_weekday_text;

    //Text field for name of day of the week
    wxSize WeekDayNameMaxSize(wxDefaultSize);
    for (wxDateTime::WeekDay d = wxDateTime::Sun;
        d != wxDateTime::Inv_WeekDay;
        d = wxDateTime::WeekDay(d+1)
    )
        WeekDayNameMaxSize.IncTo(GetTextExtent(wxGetTranslation(
            wxDateTime::GetEnglishWeekDayName(d)
        ) + " "));

    WeekDayNameMaxSize.SetHeight(-1);
    w_weekday_text = new wxStaticText(
        w_parent, wxID_ANY, "",
        wxDefaultPosition, WeekDayNameMaxSize, wxST_NO_AUTORESIZE
    );

    // Force update
    wxDateEvent dateEvent(this, w_date_picker->GetValue(), wxEVT_DATE_CHANGED);
    onDateChanged(dateEvent);

    return w_weekday_text;
}

wxSpinButton* mmDatePicker::getSpinButton()
{
    if (w_spin_btn)
        return w_spin_btn;

    const wxSize size(-1, GetBestSize().GetHeight());
    const long style = wxSP_VERTICAL | wxSP_ARROW_KEYS | wxSP_WRAP;
    w_spin_btn = m_actionRendering
        ? mmCreateActionControl<wxSpinButton>(w_parent, wxID_ANY, wxDefaultPosition, size, style)
        : new wxSpinButton(w_parent, wxID_ANY, wxDefaultPosition, size, style);
    w_spin_btn->Bind(wxEVT_SPIN, &mmDatePicker::onDateSpin, this);
    w_spin_btn->SetRange(-32768, 32768);
    w_spin_btn->SetCanFocus(false);  // Remove from tab sequence

    return w_spin_btn;
}

// -- event handlers

void mmDatePicker::onDateChanged(wxDateEvent& event)
{
#ifdef __WXMAC__  // https://github.com/moneymanagerex/moneymanagerex/issues/7821
    if (w_date_picker->GetValue().GetCentury() < 1)
        w_date_picker->SetValue(w_date_picker->GetValue().Add(wxDateSpan::Years(2000)));
#endif
    if (w_time_picker)
        m_dateTime.ParseISOCombined(
            w_date_picker->GetValue().FormatISODate() + "T" +
            w_time_picker->GetValue().FormatISOTime()
        );
    else
        m_dateTime = w_date_picker->GetValue();
    setWeekDay();

    event.SetDate(m_dateTime);
    event.Skip();
}

void mmDatePicker::onDateSpin(wxSpinEvent& WXUNUSED(event))
{
    if (!w_spin_btn)
        return;

    wxDateTime date = GetValue();
    date = date.Add(wxDateSpan::Days(w_spin_btn->GetValue()));
    setValue(date);
    wxDateEvent evt(this, GetValue(), wxEVT_DATE_CHANGED);
    GetEventHandler()->AddPendingEvent(evt);
    w_spin_btn->SetValue(0);
}

void mmDatePicker::onCharHook(wxKeyEvent& event)
{
    if (w_date_picker->HasFocus()) {
        if (event.AltDown()) { //Evaluate ALT + '...' combinations
            switch (event.GetKeyCode()) {
                case 43:               // 'ALT' + '+'
                case WXK_RIGHT:        // 'ALT' + '→'
                case WXK_NUMPAD_RIGHT :
                    incOrDecDays(1);
                    return;
                case 45:                // 'ALT' + '-'
                case WXK_LEFT:          // 'ALT' + '←'
                case WXK_NUMPAD_LEFT :
                    incOrDecDays(-1);
                    return;
                case WXK_DOWN:
                case WXK_NUMPAD_DOWN:
                    incOrDecDays(7);
                    return;
                case WXK_UP:
                case WXK_NUMPAD_UP:
                    incOrDecDays(-7);
                    return;
            }
        }
#ifdef __LINUX__
        else if (event.GetKeyCode() == WXK_ESCAPE) { // Close with 'esc'
            wxKeyEvent escEvent(wxEVT_KEY_DOWN);
            escEvent.m_keyCode = WXK_ESCAPE;
            wxPostEvent(w_date_picker, escEvent);
            return;
        }
#endif
    }
    event.Skip();
}

// Private
void mmDatePicker::incOrDecDays(int days)
{
    if (m_dateTime.IsValid()) {
        m_dateTime += wxDateSpan(0,0,0,days);
        w_date_picker->SetValue(m_dateTime);
        setWeekDay();
    }
}

void mmDatePicker::setWeekDay()
{
    if (w_weekday_text) {
        w_weekday_text->SetLabelText(wxGetTranslation(
            m_dateTime.GetEnglishWeekDayName(m_dateTime.GetWeekDay())
        ));
    }
}
