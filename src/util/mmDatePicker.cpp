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
#include "mmNativePaletteChrome.h"
#include "base/_constants.h"
#include "model/PrefModel.h"

#if defined(__WXMSW__) && wxCHECK_VERSION(3, 3, 0)
#include <commctrl.h>
#include <uxtheme.h>

namespace
{
// Keep the tested native month calendar. Only improve the weekday row
// and today's outline after its normal paint, once Windows has shown it.
struct CalendarAccent
{
    COLORREF field, text;
};

bool gridRect(HWND hwnd, MCGRIDINFO& grid, DWORD part, int row = 0, int col = 0,
    DWORD flags = MCGIF_RECT)
{
    grid = {};
    grid.cbSize = sizeof(grid);
    grid.dwPart = part;
    grid.dwFlags = flags;
    grid.iCalendar = 0;
    grid.iRow = row;
    grid.iCol = col;
    return ::SendMessageW(hwnd, MCM_GETCALENDARGRIDINFO, 0,
        reinterpret_cast<LPARAM>(&grid)) != 0;
}

bool insideCalendar(HWND hwnd, const RECT& rect)
{
    RECT client{};
    return ::GetClientRect(hwnd, &client) && !::IsRectEmpty(&rect)
        && rect.left >= client.left && rect.top >= client.top
        && rect.right <= client.right && rect.bottom <= client.bottom;
}

// Use the native hit-test rectangle: do not estimate the weekday row
// from screen coordinates, fixed pixels or the current locale.
bool weekdayRect(HWND hwnd, int col, RECT& rect)
{
    MCGRIDINFO first{};
    if (!gridRect(hwnd, first, MCGIP_CALENDARCELL, 0, col)
        || !insideCalendar(hwnd, first.rc))
        return false;
    const LONG height = first.rc.bottom - first.rc.top;
    for (LONG offset = 1; offset <= height; ++offset) {
        MCHITTESTINFO hit{};
        hit.cbSize = sizeof(hit);
        hit.pt = { (first.rc.left + first.rc.right) / 2, first.rc.top - offset };
        if (::SendMessageW(hwnd, MCM_HITTEST, 0, reinterpret_cast<LPARAM>(&hit)) != MCHT_CALENDARDAY
            || !insideCalendar(hwnd, hit.rc) || hit.rc.bottom > first.rc.top)
            continue;
        // A Windows version may report the whole weekday band. Restrict its
        // width to the first date cell's native column.
        rect = hit.rc;
        rect.left = wxMax(rect.left, first.rc.left);
        rect.right = wxMin(rect.right, first.rc.right);
        if (!::IsRectEmpty(&rect))
            return true;
    }
    return false;
}

void paintCalendarAccent(HWND hwnd, HDC dc, const CalendarAccent& accent)
{
    if (::SendMessageW(hwnd, MCM_GETCURRENTVIEW, 0, 0) != MCMV_MONTH
        || ::SendMessageW(hwnd, MCM_GETCALENDARCOUNT, 0, 0) != 1)
        return;

    const int saved = ::SaveDC(dc);
    if (!saved)
        return;
    const HFONT font = reinterpret_cast<HFONT>(::SendMessageW(hwnd, WM_GETFONT, 0, 0));
    LOGFONTW lf{};
    HFONT bold = nullptr;
    if (font && ::GetObjectW(font, sizeof(lf), &lf)) {
        lf.lfWeight = FW_BOLD;
        bold = ::CreateFontIndirectW(&lf);
    }
    if (bold || font)
        ::SelectObject(dc, bold ? bold : font);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, accent.text);
    // MCM_GETFIRSTDAYOFWEEK returns Monday=0 through Sunday=6 in LOWORD.
    const int first = LOWORD(::SendMessageW(hwnd, MCM_GETFIRSTDAYOFWEEK, 0, 0));
    if (first >= 0 && first <= 6) {
        for (int col = 0; col < 7; ++col) {
            RECT rect{};
            wchar_t name[32]{};
            if (!weekdayRect(hwnd, col, rect)
                || !::GetLocaleInfoW(LOCALE_USER_DEFAULT,
                    LOCALE_SABBREVDAYNAME1 + (first + col) % 7, name, 32))
                continue;
            mmNativePalette::Fill(dc, rect, accent.field);
            ::DrawTextW(dc, name, -1, &rect,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
    }

    SYSTEMTIME today{};
    if (::SendMessageW(hwnd, MCM_GETTODAY, 0, reinterpret_cast<LPARAM>(&today))) {
        bool done = false;
        for (int row = 0; row < 6 && !done; ++row) {
            for (int col = 0; col < 7; ++col) {
                MCGRIDINFO cell{};
                if (!gridRect(hwnd, cell, MCGIP_CALENDARCELL, row, col, MCGIF_RECT | MCGIF_DATE)
                    || !insideCalendar(hwnd, cell.rc))
                    continue;
                if (cell.stStart.wYear != today.wYear || cell.stStart.wMonth != today.wMonth
                    || cell.stStart.wDay != today.wDay)
                    continue;
                // Draw an inset light outline, not another date or selection.
                RECT rect = cell.rc;
                ::InflateRect(&rect, -1, -1);
                ::SetDCBrushColor(dc, accent.text);
                const auto brush = reinterpret_cast<HBRUSH>(::GetStockObject(DC_BRUSH));
                if (!::IsRectEmpty(&rect))
                    ::FrameRect(dc, &rect, brush);
                done = true;
                break;
            }
        }
    }
    ::RestoreDC(dc, saved);
    if (bold)
        ::DeleteObject(bold);
}

LRESULT CALLBACK calendarAccentProc(HWND hwnd, UINT msg, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, calendarAccentProc, id);
        delete reinterpret_cast<CalendarAccent*>(data);
        return ::DefSubclassProc(hwnd, msg, wParam, lParam);
    }
    // Never draw in WM_PRINTCLIENT or WM_NCPAINT, or change the native
    // invalidation path. These were involved in the earlier blank popup.
    if (msg != WM_PAINT)
        return ::DefSubclassProc(hwnd, msg, wParam, lParam);
    const CalendarAccent accent = *reinterpret_cast<const CalendarAccent*>(data);
    const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
    DWORD_PTR current{};
    if (::IsWindow(hwnd) && ::IsWindowVisible(hwnd)
        && ::GetWindowSubclass(hwnd, calendarAccentProc, id, &current) && current == data) {
        if (HDC dc = ::GetDC(hwnd)) {
            paintCalendarAccent(hwnd, dc, accent);
            ::ReleaseDC(hwnd, dc);
        }
    }
    return result;
}

void fitVisibleCalendar(HWND picker, HWND hwnd, int padding)
{
    RECT minimum{}, client{}, bounds{};
    if (!::IsWindowVisible(hwnd)
        || ::SendMessageW(hwnd, MCM_GETCALENDARCOUNT, 0, 0) != 1
        || !::SendMessageW(hwnd, MCM_GETMINREQRECT, 0, reinterpret_cast<LPARAM>(&minimum))
        || !::GetClientRect(hwnd, &client) || !::GetWindowRect(hwnd, &bounds))
        return;

    const LONG width = client.right - client.left, height = client.bottom - client.top;
    LONG needWidth = minimum.right - minimum.left, needHeight = minimum.bottom - minimum.top;
    if (!(::GetWindowLongPtrW(hwnd, GWL_STYLE) & MCS_NOTODAY)) {
        const auto todayWidth = static_cast<LONG>(::SendMessageW(hwnd, MCM_GETMAXTODAYWIDTH, 0, 0));
        needWidth = wxMax(needWidth, todayWidth + padding);

        // The native minimum/footer may still reflect the original themed
        // popup layout, even though its font and non-themed rows now need
        // extra space. Measure the actual last date row and footer font.
        LONG dateBottom = 0;
        for (int row = 0; row < 6; ++row) {
            MCGRIDINFO cell{};
            if (gridRect(hwnd, cell, MCGIP_CALENDARCELL, row, 0)
                && !::IsRectEmpty(&cell.rc))
                dateBottom = wxMax(dateBottom, cell.rc.bottom);
        }
        LONG textHeight = padding * 2;
        if (HDC dc = ::GetDC(hwnd)) {
            const int saved = ::SaveDC(dc);
            if (saved) {
                const auto font = reinterpret_cast<HFONT>(::SendMessageW(hwnd, WM_GETFONT, 0, 0));
                if (font) ::SelectObject(dc, font);
                TEXTMETRICW metrics{};
                if (::GetTextMetricsW(dc, &metrics))
                    textHeight = wxMax(textHeight, metrics.tmHeight + metrics.tmExternalLeading);
                ::RestoreDC(dc, saved);
            }
            ::ReleaseDC(hwnd, dc);
        }
        MCGRIDINFO footer{};
        if (gridRect(hwnd, footer, MCGIP_FOOTER)) {
            needHeight = wxMax(needHeight, footer.rc.bottom + padding);
            needHeight = wxMax(needHeight, footer.rc.top + textHeight + padding);
        }
        if (dateBottom > 0)
            needHeight = wxMax(needHeight, dateBottom + textHeight + padding * 2);
    }
    const LONG growX = wxMax(0L, needWidth - width);
    const LONG growY = wxMax(0L, needHeight - height);
    if ((!growX && !growY) || growX > width / 2 || growY > height / 2)
        return;

    // Some common-control versions use a separate owned popup containing
    // the month calendar. Grow both only when the direct parent is a
    // dedicated owned popup, never the main frame or a transaction dialog.
    HWND popup = hwnd;
    const bool child = (::GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) != 0;
    RECT popupBounds = bounds;
    if (child) {
        popup = ::GetParent(hwnd);
        const HWND mainRoot = ::GetAncestor(picker, GA_ROOT);
        if (!popup || popup == mainRoot || popup == picker
            || !(::GetWindowLongPtrW(popup, GWL_STYLE) & WS_POPUP)
            || (::GetWindow(popup, GW_OWNER) != picker
                && ::GetWindow(popup, GW_OWNER) != mainRoot)
            || !::GetWindowRect(popup, &popupBounds))
            return;
    }
    const LONG targetW = popupBounds.right - popupBounds.left + growX;
    const LONG targetH = popupBounds.bottom - popupBounds.top + growY;
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!::GetMonitorInfoW(::MonitorFromRect(&popupBounds, MONITOR_DEFAULTTONEAREST), &monitor)
        || targetW > monitor.rcWork.right - monitor.rcWork.left
        || targetH > monitor.rcWork.bottom - monitor.rcWork.top)
        return;
    const LONG x = wxMax(monitor.rcWork.left, wxMin(popupBounds.left, monitor.rcWork.right - targetW));
    const LONG y = wxMax(monitor.rcWork.top, wxMin(popupBounds.top, monitor.rcWork.bottom - targetH));
    if (::SetWindowPos(popup, nullptr, x, y, targetW, targetH,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER) && child && ::IsWindow(hwnd)) {
        ::SetWindowPos(hwnd, nullptr, 0, 0, bounds.right - bounds.left + growX,
            bounds.bottom - bounds.top + growY,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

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
                // DTN_DROPDOWN can arrive before Windows has completed
                // the popup's layout. Defer size and accent changes until
                // the real popup is visible; a closed/replaced child is ignored.
                CallAfter([this, calendar] {
                    if (!GetHWND() || !::IsWindow(calendar) || !::IsWindowVisible(calendar)
                        || reinterpret_cast<HWND>(::SendMessageW(GetHWND(), DTM_GETMONTHCAL, 0, 0)) != calendar)
                        return;
                    fitVisibleCalendar(GetHWND(), calendar, FromDIP(6));
                    if (!::IsWindow(calendar))
                        return;
                    DWORD_PTR old{};
                    if (!::GetWindowSubclass(calendar, calendarAccentProc, 1, &old)) {
                        auto accent = std::make_unique<CalendarAccent>(CalendarAccent{
                            mmNativePalette::RGBColour(m_calendarControlPalette.PaletteFieldColour()),
                            RGB(255, 255, 255)
                        });
                        if (::SetWindowSubclass(calendar, calendarAccentProc, 1,
                            reinterpret_cast<DWORD_PTR>(accent.get())))
                            accent.release();
                    }
                    ::InvalidateRect(calendar, nullptr, TRUE);
                });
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
