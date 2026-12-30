#include "pulse.h"
#include "network.h"
#include <sstream>
#include <string_view>

// Resource Timing can omit the HTTP status for a different origin. Keep a
// bounded fallback for this document, without query strings or credentials.
void Browser::watchNetwork(Page page) {
    ComPtr<ICoreWebView2_2> view;
    if (FAILED(page->view.As(&view))) return;
    EventRegistrationToken token{};
    auto received = [weak = std::weak_ptr<Tab>(page)](ICoreWebView2*,
            ICoreWebView2WebResourceResponseReceivedEventArgs* args) -> HRESULT {
        auto tab = weak.lock();
        if (!tab || tab->home || tab->networkStatus.size() >= 251) return S_OK;
        ComPtr<ICoreWebView2WebResourceRequest> request;
        ComPtr<ICoreWebView2WebResourceResponseView> response;
        int code = 0;
        LPWSTR uri = nullptr;
        if (FAILED(args->get_Response(&response)) || !response || FAILED(response->get_StatusCode(&code)) ||
            code < 100 || code > 599 || FAILED(args->get_Request(&request)) || !request ||
            FAILED(request->get_Uri(&uri)) || !uri) return S_OK;
        std::wstring_view url(uri);
        if (url.substr(0, 8) == L"https://" || url.substr(0, 7) == L"http://") {
            url.remove_prefix(url.find(L"://") + 3);
            url = url.substr(0, url.find_first_of(L"?#"));
            auto at = url.substr(0, url.find(L'/')).rfind(L'@');
            if (at != url.npos) url.remove_prefix(at + 1);
            auto [entry, added] = tab->networkStatus.emplace(wstring(url.substr(0, 512)), code);
            // Different requests can share a displayed path. Do not guess in that case.
            if (!added && entry->second != code) entry->second = 0;
        }
        CoTaskMemFree(uri);
        return S_OK;
    };
    view->add_WebResourceResponseReceived(
        Callback<ICoreWebView2WebResourceResponseReceivedEventHandler>(received).Get(), &token);
}

namespace {
enum { Summary = 401, Requests };

struct NetworkPanel : std::enable_shared_from_this<NetworkPanel> {
    Browser& app;
    HWND dialog, summary = nullptr, list = nullptr;
    std::weak_ptr<Tab> source;
    UINT64 navigation = 0;
    bool busy = false;
    wstring previous;
    size_t statusCount = 0;

    NetworkPanel(Browser& browser, HWND hwnd) : app(browser), dialog(hwnd) {}

    void display(const wstring& text) {
        auto tab = source.lock();
        size_t count = tab ? tab->networkStatus.size() : 0;
        if (previous == text && statusCount == count) return;
        statusCount = count;
        previous = text;
        std::wistringstream data(text);
        wstring line;
        std::getline(data, line);
        SetWindowTextW(summary, line.substr(0, 160).c_str());
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        int row = 0;
        while (row < 251 && std::getline(data, line)) {
            std::wistringstream fields(line);
            wstring cells[4];
            if (!std::getline(fields, cells[0], L'\t') || !std::getline(fields, cells[1], L'\t') ||
                !std::getline(fields, cells[2], L'\t') || !std::getline(fields, cells[3])) continue;
            if (tab && cells[1] == L"—") {
                auto it = tab->networkStatus.find(cells[0]);
                if (it != tab->networkStatus.end() && it->second) cells[1] = std::to_wstring(it->second);
            }
            if (row == ListView_GetItemCount(list)) {
                LVITEMW item{};
                item.mask = LVIF_TEXT;
                item.iItem = row;
                item.pszText = cells[0].data();
                ListView_InsertItem(list, &item);
            } else ListView_SetItemText(list, row, 0, cells[0].data());
            for (int i = 1; i < 4; ++i) ListView_SetItemText(list, row, i, cells[i].data());
            ++row;
        }
        while (ListView_GetItemCount(list) > row) ListView_DeleteItem(list, row);
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
    }

    void refresh() {
        const auto tab = app.active;
        if (!tab || tab->home || !tab->view) {
            source.reset();
            display(L"Open a web page to see requests.");
            return;
        }
        if (source.lock() != tab || navigation != tab->navigationId) {
            source = tab;
            navigation = tab->navigationId;
            display(L"Reading requests…");
            busy = false;
        }
        if (busy) return;
        ComPtr<ICoreWebView2_21> view;
        if (FAILED(tab->view.As(&view))) {
            display(L"Network information unavailable.");
            return;
        }
        busy = true;
        auto done = Callback<ICoreWebView2ExecuteScriptWithResultCompletedHandler>(
            [weak = weak_from_this(), page = source, id = navigation]
            (HRESULT hr, ICoreWebView2ExecuteScriptResult* result) -> HRESULT {
                auto panel = weak.lock();
                auto tab = page.lock();
                if (!panel || !tab || panel->source.lock() != tab || panel->navigation != id) return S_OK;
                panel->busy = false;
                if (panel->app.active != tab || tab->home || tab->navigationId != id) return S_OK;
                LPWSTR text = nullptr;
                BOOL ok = FALSE;
                if (SUCCEEDED(hr) && result && SUCCEEDED(result->TryGetResultAsString(&text, &ok)) &&
                    ok && text && *text && wcsnlen(text, 150001) <= 150000) panel->display(text);
                else panel->display(L"Network information unavailable.");
                CoTaskMemFree(text);
                return S_OK;
            });
        if (FAILED(view->ExecuteScriptWithResult(wide(pulse_network_script).c_str(), done.Get()))) {
            busy = false;
            display(L"Network information unavailable.");
        }
    }

    void layout() {
        RECT r{};
        GetClientRect(dialog, &r);
        int pad = app.px(12), width = r.right - 2*pad, top = app.px(46);
        MoveWindow(summary, pad, 0, width, top, TRUE);
        MoveWindow(list, pad, top, width, r.bottom - top - pad, TRUE);
        ListView_SetColumnWidth(list, 0, width - app.px(284) - GetSystemMetricsForDpi(SM_CXVSCROLL, app.dpi));
    }

    void init() {
        SetWindowTextW(dialog, L"Network – Pulse");
        BOOL dark = TRUE;
        DwmSetWindowAttribute(dialog, 20, &dark, sizeof(dark));
        RECT parent{};
        GetWindowRect(app.window, &parent);
        const int width = app.px(800), height = app.px(430);
        SetWindowPos(dialog, nullptr, parent.left + std::max(0L, (parent.right-parent.left-width)/2),
                     parent.top + std::max(0L, (parent.bottom-parent.top-height)/2), width, height, SWP_NOZORDER);
        auto child = [&](LPCWSTR type, DWORD style, int id) {
            HWND ctrl = CreateWindowExW(0, type, L"", WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
                dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            SendMessageW(ctrl, WM_SETFONT, (WPARAM)app.font, FALSE);
            return ctrl;
        };
        summary = child(L"STATIC", SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX, Summary);
        list = child(WC_LISTVIEWW, WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER, Requests);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        ListView_SetBkColor(list, RGB(29,31,40));
        ListView_SetTextBkColor(list, RGB(29,31,40));
        ListView_SetTextColor(list, RGB(245,246,250));
        const wchar_t* labels[] = {L"Request", L"HTTP", L"Size", L"Time"};
        const int widths[] = {450, 72, 108, 104};
        for (int i = 0; i < 4; ++i) {
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
            col.pszText = const_cast<LPWSTR>(labels[i]);
            col.cx = app.px(widths[i]);
            col.fmt = i ? LVCFMT_RIGHT : LVCFMT_LEFT;
            ListView_InsertColumn(list, i, &col);
        }
        layout();
        refresh();
        SetTimer(dialog, 1, 1000, nullptr);
    }

    static INT_PTR CALLBACK procedure(HWND dialog, UINT msg, WPARAM w, LPARAM l) {
        // The dialog owns the panel. Pending WebView callbacks only hold weak references.
        using Owner = std::shared_ptr<NetworkPanel>;
        if (msg == WM_INITDIALOG) {
            auto& app = *reinterpret_cast<Browser*>(l);
            auto owner = new Owner(std::make_shared<NetworkPanel>(app, dialog));
            SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(owner));
            app.network = dialog;
            app.redraw();
            (*owner)->init();
            return TRUE;
        }
        auto owner = reinterpret_cast<Owner*>(GetWindowLongPtrW(dialog, DWLP_USER));
        if (!owner) return FALSE;
        auto panel = owner->get();
        switch (msg) {
        case WM_CTLCOLORDLG: case WM_CTLCOLORSTATIC:
            SetTextColor((HDC)w, RGB(245,246,250));
            SetBkColor((HDC)w, RGB(20,22,28));
            return (INT_PTR)panel->app.field;
        case WM_GETMINMAXINFO:
            reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {panel->app.px(520), panel->app.px(200)};
            return TRUE;
        case WM_SIZE: if (panel->list) panel->layout(); return TRUE;
        case WM_TIMER: if (IsWindowVisible(dialog)) panel->refresh(); return TRUE;
        case WM_COMMAND: if (LOWORD(w) != IDCANCEL) return FALSE; [[fallthrough]];
        case WM_CLOSE: DestroyWindow(dialog); return TRUE;
        case WM_NCDESTROY:
            KillTimer(dialog, 1);
            panel->app.network = nullptr;
            panel->app.redraw();
            SetWindowLongPtrW(dialog, DWLP_USER, 0);
            delete owner;
            break;
        }
        return FALSE;
    }
};
}

void Browser::showNetwork() {
    if (network) { SetForegroundWindow(network); return; }
    INITCOMMONCONTROLSEX init{sizeof(init), ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&init);
    struct alignas(DWORD) { DLGTEMPLATE header; WORD menu, cls, title; } dlg{};
    dlg.header.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
    HWND hwnd = CreateDialogIndirectParamW(GetModuleHandleW(nullptr), &dlg.header, window,
        NetworkPanel::procedure, reinterpret_cast<LPARAM>(this));
    if (hwnd) ShowWindow(hwnd, SW_SHOWNORMAL);
}
