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
#include <wx/intl.h>
#include <initializer_list>

namespace
{
// Paint only the native calendar's low-contrast details. The calendar remains
// responsible for hit testing, mouse/keyboard navigation, range validation,
// month/year view and accessibility. Grid geometry is queried from Windows,
// never inferred from fixed pixel offsets.
struct CalendarDetails
{
    COLORREF field, text, selected, accent;
};

COLORREF calendarRGB(const wxColour& colour)
{
    return RGB(colour.Red(), colour.Green(), colour.Blue());
}

bool calendarGrid(HWND calendar, MCGRIDINFO& grid, DWORD part, DWORD flags,
    int row = 0, int col = 0, wchar_t* name = nullptr, size_t count = 0)
{
    grid = {};
    grid.cbSize = sizeof(grid);
    grid.dwPart = part;
    grid.dwFlags = flags;
    grid.iCalendar = 0;
    grid.iRow = row;
    grid.iCol = col;
    grid.pszName = name;
    grid.cchName = count;
    return ::SendMessageW(calendar, MCM_GETCALENDARGRIDINFO, 0,
        reinterpret_cast<LPARAM>(&grid)) != 0;
}

bool calendarRect(HWND calendar, const RECT& rect)
{
    RECT client{};
    return ::GetClientRect(calendar, &client)
        && rect.left >= client.left && rect.top >= client.top
        && rect.right <= client.right && rect.bottom <= client.bottom
        && rect.right > rect.left && rect.bottom > rect.top;
}

DWORD calendarHit(HWND calendar, const RECT& rect, MCHITTESTINFO* result = nullptr)
{
    MCHITTESTINFO hit{};
    hit.cbSize = sizeof(hit);
    hit.pt.x = (rect.left + rect.right) / 2;
    hit.pt.y = (rect.top + rect.bottom) / 2;
    const DWORD part = static_cast<DWORD>(::SendMessageW(calendar, MCM_HITTEST, 0,
        reinterpret_cast<LPARAM>(&hit)));
    if (result)
        *result = hit;
    return part;
}

void calendarFill(HDC dc, const RECT& rect, COLORREF colour, bool frame = false)
{
    if (HBRUSH brush = ::CreateSolidBrush(colour)) {
        if (frame)
            ::FrameRect(dc, &rect, brush);
        else
            ::FillRect(dc, &rect, brush);
        ::DeleteObject(brush);
    }
}

void calendarText(HDC dc, RECT rect, const wchar_t* label)
{
    ::DrawTextW(dc, label, -1, &rect,
        DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
}

void paintCalendarDetails(HWND calendar, HDC dc, const CalendarDetails& colours)
{
    if (!dc || ::SendMessageW(calendar, MCM_GETCURRENTVIEW, 0, 0) != MCMV_MONTH)
        return;

    const int saved = ::SaveDC(dc);
    if (!saved)
        return;
    if (auto font = reinterpret_cast<HFONT>(::SendMessageW(calendar, WM_GETFONT, 0, 0)))
        ::SelectObject(dc, font);
    ::SetTextColor(dc, colours.text);
    ::SetBkMode(dc, TRANSPARENT);

    // In the month view, request the weekday row. If it is not exposed
    // as row -1, use the first date row to locate a weekday with hit testing.
    // Always use the native hit rectangle (or the explicit grid cell) when
    // drawing; do not paint an estimated rectangle over the calendar title.
    for (int col = 0; col < 7; ++col) {
        MCGRIDINFO grid{};
        MCHITTESTINFO hit{};
        RECT rect{};
        bool found = calendarGrid(calendar, grid, MCGIP_CALENDARCELL, MCGIF_RECT, -1, col)
            && calendarRect(calendar, grid.rc)
            && calendarHit(calendar, grid.rc, &hit) == MCHT_CALENDARDAY;
        if (found)
            rect = grid.rc;
        else if (calendarGrid(calendar, grid, MCGIP_CALENDARCELL, MCGIF_RECT, 0, col)
            && calendarRect(calendar, grid.rc)) {
            const LONG height = grid.rc.bottom - grid.rc.top;
            for (LONG offset = 1; offset <= height; ++offset) {
                RECT probe{grid.rc.left, grid.rc.top - offset,
                    grid.rc.right, grid.rc.top - offset + 1};
                if (calendarHit(calendar, probe, &hit) == MCHT_CALENDARDAY
                    && calendarRect(calendar, hit.rc)
                    && hit.rc.right - hit.rc.left <= grid.rc.right - grid.rc.left + 2
                    && hit.rc.bottom <= grid.rc.top) {
                    rect = hit.rc;
                    found = true;
                    break;
                }
            }
        }
        if (!found || !hit.st.wYear || hit.st.wDayOfWeek > 6)
            continue;
        wchar_t name[32]{};
        // Windows reports the actual weekday for this column; respect locale
        // and first-day-of-week changes instead of starting from a fixed Monday.
        if (!::GetLocaleInfoW(LOCALE_USER_DEFAULT,
            LOCALE_SABBREVDAYNAME1 + (hit.st.wDayOfWeek + 6) % 7, name, 32))
            continue;
        if (rect.bottom - rect.top > 2)
            --rect.bottom;
        calendarFill(dc, rect, colours.field);
        calendarText(dc, rect, name);
    }

    SYSTEMTIME today{};
    ::SendMessageW(calendar, MCM_GETTODAY, 0, reinterpret_cast<LPARAM>(&today));
    // Draw selection and today's outline using the real native cell positions.
    // Do not touch the text or disabled state of other dates.
    for (int row = 0; row < 6; ++row) {
        for (int col = 0; col < 7; ++col) {
            MCGRIDINFO grid{};
            if (!calendarGrid(calendar, grid, MCGIP_CALENDARCELL,
                MCGIF_DATE | MCGIF_RECT, row, col) || !calendarRect(calendar, grid.rc))
                continue;
            const auto& date = grid.stStart;
            const bool isToday = today.wYear && date.wYear == today.wYear
                && date.wMonth == today.wMonth && date.wDay == today.wDay;
            if (!grid.bSelected && !isToday)
                continue;
            RECT rect = grid.rc;
            const DWORD hit = calendarHit(calendar, rect);
            if (hit != MCHT_CALENDARDATE && hit != MCHT_CALENDARDATENEXT
                && hit != MCHT_CALENDARDATEPREV && hit != MCHT_CALENDARDATEMIN
                && hit != MCHT_CALENDARDATEMAX)
                continue;
            if (grid.bSelected && date.wDay >= 1 && date.wDay <= 31) {
                // Inset the fill so the adjacent date cells are not touched.
                ::InflateRect(&rect, -1, -1);
                if (!calendarRect(calendar, rect))
                    continue;
                calendarFill(dc, rect, colours.selected);
                wchar_t name[16]{};
                MCGRIDINFO named{};
                if (!calendarGrid(calendar, named, MCGIP_CALENDARCELL,
                    MCGIF_NAME, row, col, name, 16) || !name[0]) {
                    const wxString day = wxString::Format("%u", static_cast<unsigned>(date.wDay));
                    calendarText(dc, rect, day.wc_str());
                } else {
                    calendarText(dc, rect, name);
                }
                // Visible selected cell even if the native focus rectangle
                // would otherwise be covered by the new fill.
                calendarFill(dc, rect, colours.accent, true);
            }
            if (isToday) {
                calendarFill(dc, rect, colours.accent, true);
                ::InflateRect(&rect, -1, -1);
                if (calendarRect(calendar, rect))
                    calendarFill(dc, rect, colours.accent, true);
            }
        }
    }

    // Native previous/next controls are painted only when Windows reports
    // their rectangle and hit target. Keep the date range limits visible.
    SYSTEMTIME range[2]{}, visible[2]{};
    const DWORD limits = static_cast<DWORD>(::SendMessageW(calendar, MCM_GETRANGE,
        0, reinterpret_cast<LPARAM>(range)));
    if (::SendMessageW(calendar, MCM_GETMONTHRANGE, GMR_VISIBLE,
        reinterpret_cast<LPARAM>(visible)) > 0) {
        const auto month = [](const SYSTEMTIME& d) {
            return static_cast<int>(d.wYear) * 12 + d.wMonth;
        };
        POINT cursor{};
        const bool hasCursor = ::GetCursorPos(&cursor) && ::ScreenToClient(calendar, &cursor);
        for (const bool prev : {true, false}) {
            MCGRIDINFO button{};
            if (!calendarGrid(calendar, button, prev ? MCGIP_PREV : MCGIP_NEXT, MCGIF_RECT)
                || !calendarRect(calendar, button.rc)
                || calendarHit(calendar, button.rc) != (prev ? MCHT_TITLEBTNPREV : MCHT_TITLEBTNNEXT))
                continue;
            const RECT rect = button.rc;
            const LONG width = rect.right - rect.left, height = rect.bottom - rect.top;
            if (width < 7 || height < 7)
                continue;
            const bool enabled = prev ? !(limits & GDTR_MIN) || month(visible[0]) > month(range[0])
                                      : !(limits & GDTR_MAX) || month(visible[1]) < month(range[1]);
            const bool hot = enabled && hasCursor && ::PtInRect(&rect, cursor);
            calendarFill(dc, rect, hot ? colours.selected : colours.field);
            calendarFill(dc, rect, enabled ? colours.accent : colours.selected, true);
            const LONG x = (rect.left + rect.right) / 2;
            const LONG y = (rect.top + rect.bottom) / 2;
            const LONG radius = wxMax(2L, wxMin(width, height) / 4);
            POINT points[] = {
                {x + (prev ? -radius : radius), y},
                {x + (prev ? radius : -radius), y - radius},
                {x + (prev ? radius : -radius), y + radius}
            };
            const COLORREF arrow = enabled ? colours.text : colours.selected;
            HBRUSH brush = ::CreateSolidBrush(arrow);
            if (brush) {
                const auto oldBrush = ::SelectObject(dc, brush);
                const auto oldPen = ::SelectObject(dc, ::GetStockObject(NULL_PEN));
                ::Polygon(dc, points, 3);
                ::SelectObject(dc, oldPen);
                ::SelectObject(dc, oldBrush);
                ::DeleteObject(brush);
            }
        }
    }

    // The footer is a native today link. Keep its original hit area; use the
    // actual footer bounds to draw a readable caption and its today marker.
    MCGRIDINFO footer{};
    if (today.wYear && calendarGrid(calendar, footer, MCGIP_FOOTER, MCGIF_RECT)
        && calendarRect(calendar, footer.rc) && calendarHit(calendar, footer.rc) == MCHT_TODAYLINK) {
        wchar_t date[80]{};
        if (::GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &today, nullptr, date, 80)) {
            const wxString label = wxGetTranslation("Today") + ": " + wxString(date);
            RECT rect = footer.rc;
            SIZE extent{};
            const int len = static_cast<int>(label.length());
            if (::GetTextExtentPoint32W(dc, label.wc_str(), len, &extent)) {
                const LONG mark = wxMin(extent.cy - 3, static_cast<LONG>(12 * ::GetDeviceCaps(dc, LOGPIXELSX) / 96));
                if (mark >= 5 && extent.cx + mark + 6 <= rect.right - rect.left
                    && extent.cy <= rect.bottom - rect.top) {
                    calendarFill(dc, rect, colours.field);
                    const LONG left = rect.left + (rect.right - rect.left - extent.cx - mark - 6) / 2;
                    const LONG top = rect.top + (rect.bottom - rect.top - mark) / 2;
                    RECT square{left, top, left + mark, top + mark};
                    calendarFill(dc, square, colours.accent, true);
                    ::InflateRect(&square, -1, -1);
                    calendarFill(dc, square, colours.accent, true);
                    rect.left = left + mark + 6;
                    rect.right = rect.left + extent.cx;
                    calendarText(dc, rect, label.wc_str());
                }
            }
        }
    }
    ::RestoreDC(dc, saved);
}

void paintCalendarBorder(HWND calendar, const CalendarDetails& colours)
{
    RECT bounds{}, client{};
    POINT origin{};
    if (!::GetWindowRect(calendar, &bounds) || !::GetClientRect(calendar, &client)
        || !::ClientToScreen(calendar, &origin))
        return;
    const LONG width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    // Keep painting strictly outside the native client area.
    const LONG inset = wxMin(wxMin(origin.x - bounds.left, origin.y - bounds.top),
        wxMin(bounds.right - origin.x - client.right, bounds.bottom - origin.y - client.bottom));
    if (inset <= 0)
        return;
    if (HDC dc = ::GetWindowDC(calendar)) {
        RECT frame{0, 0, width, height};
        for (LONG i = 0; i < wxMin(2L, inset); ++i) {
            calendarFill(dc, frame, colours.selected, true);
            ::InflateRect(&frame, -1, -1);
        }
        ::ReleaseDC(calendar, dc);
    }
}

LRESULT CALLBACK calendarDetailsProc(HWND hwnd, UINT msg, WPARAM wParam,
    LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    auto* details = reinterpret_cast<CalendarDetails*>(data);
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, calendarDetailsProc, id);
        delete details;
        return ::DefSubclassProc(hwnd, msg, wParam, lParam);
    }
    if (msg != WM_PAINT && msg != WM_PRINTCLIENT && msg != WM_NCPAINT)
        return ::DefSubclassProc(hwnd, msg, wParam, lParam);

    const CalendarDetails colours = *details;
    const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
    if (::IsWindow(hwnd) && msg == WM_NCPAINT) {
        paintCalendarBorder(hwnd, colours);
    } else if (::IsWindow(hwnd)) {
        HDC dc = msg == WM_PRINTCLIENT ? reinterpret_cast<HDC>(wParam) : ::GetDC(hwnd);
        paintCalendarDetails(hwnd, dc, colours);
        if (msg == WM_PAINT && dc)
            ::ReleaseDC(hwnd, dc);
    }
    return result;
}

void fitCalendar(HWND calendar)
{
    RECT minimum{}, client{}, bounds{};
    if (!::SendMessageW(calendar, MCM_GETMINREQRECT, 0, reinterpret_cast<LPARAM>(&minimum))
        || !::GetClientRect(calendar, &client) || !::GetWindowRect(calendar, &bounds))
        return;
    const LONG width = bounds.right - bounds.left
        + wxMax(0L, minimum.right - minimum.left - (client.right - client.left));
    const LONG height = bounds.bottom - bounds.top
        + wxMax(0L, minimum.bottom - minimum.top - (client.bottom - client.top));
    if (width <= bounds.right - bounds.left && height <= bounds.bottom - bounds.top)
        return;
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!::GetMonitorInfoW(::MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    if (width > monitor.rcWork.right - monitor.rcWork.left
        || height > monitor.rcWork.bottom - monitor.rcWork.top)
        return;
    const LONG x = wxMax(monitor.rcWork.left, wxMin(bounds.left, monitor.rcWork.right - width));
    const LONG y = wxMax(monitor.rcWork.top, wxMin(bounds.top, monitor.rcWork.bottom - height));
    ::SetWindowPos(calendar, nullptr, x, y, width, height,
        SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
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
                fitCalendar(calendar);
                // The native child is transient. Own colours independently of
                // the date picker because Windows destroys the child on close.
                DWORD_PTR existing = 0;
                if (!::GetWindowSubclass(calendar, calendarDetailsProc, 1, &existing)) {
                    auto details = std::make_unique<CalendarDetails>(CalendarDetails{
                        calendarRGB(m_calendarControlPalette.PaletteFieldColour()),
                        calendarRGB(m_calendarControlPalette.PaletteTextColour()),
                        calendarRGB(m_calendarControlPalette.PaletteSelectionColour()),
                        calendarRGB(m_calendarControlPalette.PaletteTextColour())
                    });
                    if (::SetWindowSubclass(calendar, calendarDetailsProc, 1,
                        reinterpret_cast<DWORD_PTR>(details.get())))
                        details.release();
                }
                ::RedrawWindow(calendar, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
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
