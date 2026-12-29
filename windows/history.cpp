#include "pulse.h"
#include <shlwapi.h>

namespace {
enum { Filter = 101, Results, Clear, Status };
struct Visit { wstring url, title, stamp; };

struct HistoryDialog {
    Browser& app;
    HWND filter = nullptr, list = nullptr, status = nullptr, clear = nullptr, open = nullptr;
    std::vector<Visit> rows;
    wstring selected;
    bool readable = false;

    explicit HistoryDialog(Browser& browser) : app(browser) {}

    void refresh() {
        wchar_t query[256]{};
        GetWindowTextW(filter, query, 256);
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(list);
        for (auto& row : rows) {
            if (*query && !StrStrIW(row.url.c_str(), query) && !StrStrIW(row.title.c_str(), query)) continue;
            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_PARAM;
            item.iItem = ListView_GetItemCount(list);
            item.pszText = row.title.empty() ? row.url.data() : row.title.data();
            item.lParam = reinterpret_cast<LPARAM>(&row);
            int i = ListView_InsertItem(list, &item);
            ListView_SetItemText(list, i, 1, row.url.data());
            ListView_SetItemText(list, i, 2, row.stamp.data());
        }
        bool any = ListView_GetItemCount(list) != 0;
        if (any) ListView_SetItemState(list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
        EnableWindow(open, any);
        EnableWindow(clear, !rows.empty() || !readable);
        SetWindowTextW(status, !readable ? L"Cannot read history." :
            app.historyWriteFailed ? L"Could not save the last visit." :
            rows.empty() ? L"No history yet" : any ? L"Most recent first" : L"No matches");
    }

    void init(HWND dialog) {
        SetWindowTextW(dialog, L"History – Pulse");
        BOOL dark = TRUE;
        DwmSetWindowAttribute(dialog, 20, &dark, sizeof(dark));
        RECT parent{};
        GetWindowRect(app.window, &parent);
        int w = std::min(app.px(840), int(parent.right-parent.left));
        int h = std::min(app.px(550), int(parent.bottom-parent.top));
        SetWindowPos(dialog, nullptr, parent.left + (parent.right-parent.left-w)/2,
                     parent.top + (parent.bottom-parent.top-h)/2, w, h, SWP_NOZORDER);
        RECT rc{};
        GetClientRect(dialog, &rc);
        const int pad = app.px(14), inner = rc.right - 2*pad, btn = app.px(80);
        const int line = app.px(32), bottom = rc.bottom - pad - line;
        auto child = [&](LPCWSTR type, LPCWSTR label, DWORD style, int id, int x, int y, int width, int height) {
            HWND ctrl = CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | style, x, y, width, height,
                dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            SendMessageW(ctrl, WM_SETFONT, (WPARAM)app.font, FALSE);
            return ctrl;
        };
        child(L"STATIC", L"&Search history", SS_CENTERIMAGE, -1, pad, pad, app.px(110), line);
        filter = child(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, Filter,
                       pad+app.px(112), pad+app.px(4), inner-app.px(112), app.px(25));
        SendMessageW(filter, EM_SETLIMITTEXT, 255, 0);
        list = child(WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                     LVS_NOSORTHEADER, Results, pad, 2*pad+line, inner, bottom-3*pad-line);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        ListView_SetBkColor(list, RGB(29,31,40));
        ListView_SetTextBkColor(list, RGB(29,31,40));
        ListView_SetTextColor(list, RGB(245,246,250));
        int available = inner - GetSystemMetricsForDpi(SM_CXVSCROLL, app.dpi) - app.px(158);
        auto column = [&](int i, const wchar_t* name, int width) {
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH;
            col.pszText = const_cast<LPWSTR>(name);
            col.cx = width;
            ListView_InsertColumn(list, i, &col);
        };
        column(0, L"Page", available * 2/5);
        column(1, L"Address", available * 3/5);
        column(2, L"Last visit", app.px(156));
        clear = child(L"BUTTON", L"C&lear history…", WS_TABSTOP, Clear, pad, bottom, app.px(123), line);
        status = child(L"STATIC", L"", SS_CENTERIMAGE | SS_ENDELLIPSIS, Status,
                       2*pad+app.px(123), bottom, inner-app.px(123)-2*btn-3*pad, line);
        open = child(L"BUTTON", L"&Open", WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, inner-2*btn, bottom, btn, line);
        child(L"BUTTON", L"Close", WS_TABSTOP, IDCANCEL, inner+pad-btn, bottom, btn, line);
        readable = pulse_history(&rows, app.historyPath.c_str()) != 0;
        refresh();
        SetFocus(filter);
    }

    static INT_PTR CALLBACK procedure(HWND dialog, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_INITDIALOG) {
            SetWindowLongPtrW(dialog, DWLP_USER, l);
            reinterpret_cast<HistoryDialog*>(l)->init(dialog);
            return FALSE;
        }
        auto self = reinterpret_cast<HistoryDialog*>(GetWindowLongPtrW(dialog, DWLP_USER));
        if (!self) return FALSE;
        if (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLOREDIT) {
            SetTextColor((HDC)w, RGB(245,246,250));
            SetBkColor((HDC)w, RGB(20,22,28));
            return (INT_PTR)self->app.field;
        }
        if (msg == WM_NOTIFY && ((NMHDR*)l)->idFrom == Results && ((NMHDR*)l)->code == NM_DBLCLK) {
            if (((NMITEMACTIVATE*)l)->iItem >= 0) SendMessageW(dialog, WM_COMMAND, IDOK, 0);
            return TRUE;
        }
        if (msg != WM_COMMAND) return FALSE;
        switch (LOWORD(w)) {
        case Filter:
            if (HIWORD(w) == EN_CHANGE && self->list) self->refresh();
            return TRUE;
        case Clear:
            if (MessageBoxW(dialog, L"Delete all pages from Pulse history?", L"Clear history",
                            MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
                if (!pulse_clear_history(self->app.historyPath.c_str())) {
                    MessageBoxW(dialog, L"Could not clear history.", L"Pulse", MB_ICONERROR);
                    return TRUE;
                }
                self->rows.clear();
                self->readable = true;
                self->app.historyWriteFailed = false;
                self->refresh();
                SetFocus(self->filter);
            }
            return TRUE;
        case IDOK: {
            LVITEMW item{};
            item.mask = LVIF_PARAM;
            item.iItem = ListView_GetNextItem(self->list, -1, LVNI_SELECTED);
            if (item.iItem < 0 || !ListView_GetItem(self->list, &item)) return TRUE;
            self->selected = reinterpret_cast<Visit*>(item.lParam)->url;
            EndDialog(dialog, IDOK);
            return TRUE;
        }
        case IDCANCEL: EndDialog(dialog, IDCANCEL); return TRUE;
        }
        return FALSE;
    }
};
}

extern "C" void pulse_history_row(std::vector<Visit>* rows, const char* url, const char* title, const char* stamp) {
    rows->push_back({wide(url), wide(title), wide(stamp)});
}

void Browser::showHistory() {
    INITCOMMONCONTROLSEX init{sizeof(init), ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&init);
    // The controls are laid out in physical pixels at the browser's DPI.
    struct alignas(DWORD) { DLGTEMPLATE header; WORD menu, cls, title; } dlg{};
    dlg.header.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    HistoryDialog history(*this);
    auto result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &dlg.header, window,
        HistoryDialog::procedure, reinterpret_cast<LPARAM>(&history));
    if (result == IDOK && active && pulse_allowed(utf8(history.selected).c_str())) navigate(history.selected);
}
