#include "pulse.h"
#include <shlwapi.h>

namespace {
void bookmarkRow(void* context, const char* url, const char* title, int) {
    auto& links = static_cast<Browser*>(context)->bookmarks;
    links.push_back({wide(url), wide(*title ? title : url)});
}

void tabRow(void* context, const char* url, const char*, int selected) {
    auto app = static_cast<Browser*>(context);
    auto page = std::make_shared<Tab>();
    page->title = page->address = page->committed = wide(url);
    page->deferred = true;
    app->tabs.push_back(page);
    if (selected) app->active = page;
}

ComPtr<ICoreWebView2Profile> webProfile(Page page) {
    ComPtr<ICoreWebView2_13> view;
    ComPtr<ICoreWebView2Profile> profile;
    if (page->view && SUCCEEDED(page->view.As(&view))) view->get_Profile(&profile);
    return profile;
}

// Do not reload a replacement document if the user navigated during the clear.
void reloadWithoutCache(std::weak_ptr<Tab> weak, UINT64 navigation) {
    auto tab = weak.lock();
    if (!tab || tab->home || tab->navigationId != navigation) return;
    auto done = [weak, navigation](HRESULT result, LPCWSTR) -> HRESULT {
        if (FAILED(result)) {
            if (auto page = weak.lock(); page && page->navigationId == navigation)
                page->view->Reload(); // The profile cache has already been cleared.
        }
        return S_OK;
    };
    auto callback = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(done);
    HRESULT hr = tab->view->CallDevToolsProtocolMethod(L"Page.reload", LR"({"ignoreCache":true})", callback.Get());
    if (FAILED(hr)) done(hr, nullptr);
}

enum { Engine = 301, Homepage, Folder, Restore, TabsLeft, GamePerformance };
const wchar_t* engines[] = {L"Brave Search", L"DuckDuckGo", L"Google"};

INT_PTR CALLBACK settingsProc(HWND dialog, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        auto& b = *reinterpret_cast<Browser*>(l);
        SetWindowLongPtrW(dialog, DWLP_USER, l);
        SetWindowTextW(dialog, L"Settings – Pulse");
        RECT parent{};
        GetWindowRect(b.window, &parent);
        int width = b.px(480), height = b.px(441);
        SetWindowPos(dialog, nullptr, parent.left+(parent.right-parent.left-width)/2,
            std::max(0L, parent.top+(parent.bottom-parent.top-height)/2), width, height, SWP_NOZORDER);
        auto child = [&](LPCWSTR type, LPCWSTR label, DWORD style, int id,
                         int x, int y, int cw, int ch) {
            HWND h = CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | style, b.px(x),
                b.px(y), b.px(cw), b.px(ch), dialog, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(h, WM_SETFONT, (WPARAM)b.font, FALSE);
            return h;
        };
        child(L"STATIC", L"&Search engine", 0, -1, 16, 16, 420, 22);
        auto box = child(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, Engine, 16, 40, 426, 125);
        for (auto name : engines) SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)name);
        SendMessageW(box, CB_SETCURSEL, b.prefs.engine, 0);
        child(L"STATIC", L"&Home and new tabs (https://… or blank)", 0, -1, 16, 78, 427, 22);
        constexpr DWORD input = WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL;
        child(L"EDIT", wide(b.prefs.home).c_str(), input, Homepage, 16, 102, 426, 26);
        child(L"STATIC", L"&Download folder (blank for system default)", 0, -1, 16, 142, 428, 22);
        child(L"EDIT", wide(b.prefs.folder).c_str(), input, Folder, 16, 166, 426, 26);
        child(L"BUTTON", L"&Restore open tabs at startup", WS_TABSTOP | BS_AUTOCHECKBOX, Restore, 16, 209, 425, 28);
        CheckDlgButton(dialog, Restore, b.prefs.restore ? BST_CHECKED : BST_UNCHECKED);
        child(L"BUTTON", L"Show tabs in the &left sidebar", WS_TABSTOP | BS_AUTOCHECKBOX, TabsLeft, 16, 241, 425, 28);
        CheckDlgButton(dialog, TabsLeft, b.prefs.tabs_left ? BST_CHECKED : BST_UNCHECKED);
        child(L"BUTTON", L"Reduce &GPU load in Grand šverc (80% render scale)", WS_TABSTOP | BS_AUTOCHECKBOX,
              GamePerformance, 16, 273, 425, 28);
        CheckDlgButton(dialog, GamePerformance, b.prefs.game_performance ? BST_CHECKED : BST_UNCHECKED);
        child(L"STATIC", L"Reload the game to apply. Uncheck for full resolution.", 0, -1, 34, 302, 405, 24);
        child(L"BUTTON", L"Save", WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, 254, 345, 90, 32);
        child(L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL, 352, 345, 90, 32);
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    if (LOWORD(w) == IDCANCEL) { EndDialog(dialog, IDCANCEL); return TRUE; }
    if (LOWORD(w) != IDOK) return FALSE;
    auto& b = *reinterpret_cast<Browser*>(GetWindowLongPtrW(dialog, DWLP_USER));
    PulsePrefs next{};
    next.engine = (int)SendDlgItemMessageW(dialog, Engine, CB_GETCURSEL, 0, 0);
    next.restore = IsDlgButtonChecked(dialog, Restore) == BST_CHECKED;
    next.tabs_left = IsDlgButtonChecked(dialog, TabsLeft) == BST_CHECKED;
    next.game_performance = IsDlgButtonChecked(dialog, GamePerformance) == BST_CHECKED;
    auto value = [&](int id) {
        auto edit = GetDlgItem(dialog, id);
        wstring s(GetWindowTextLengthW(edit)+1, 0);
        s.resize(GetWindowTextW(edit, s.data(), (int)s.size()));
        return s;
    };
    auto home = utf8(value(Homepage));
    if (home.size() >= sizeof(next.home) || (!home.empty() && !pulse_valid_url(home.c_str()))) {
        MessageBoxW(dialog, L"Enter an HTTP or HTTPS address without credentials.", L"Home page", MB_ICONWARNING);
        return TRUE;
    }
    auto path = value(Folder);
    auto folder = utf8(path);
    if (folder.size() >= sizeof(next.folder) || (!path.empty() &&
            (PathIsRelativeW(path.c_str()) || !PathIsDirectoryW(path.c_str())))) {
        MessageBoxW(dialog, L"Enter the full path of an existing folder.", L"Downloads", MB_ICONWARNING);
        return TRUE;
    }
    strcpy_s(next.home, home.c_str());
    strcpy_s(next.folder, folder.c_str());
    if (!pulse_set_prefs(b.storage, &next)) {
        MessageBoxW(dialog, L"Could not save settings.", L"Pulse", MB_ICONERROR);
        return TRUE;
    }
    const bool gameChanged = b.prefs.game_performance != next.game_performance;
    b.prefs = next;
    if (gameChanged) for (auto& page : b.tabs) b.configureGameScale(page);
    b.layout();
    for (auto& page : b.tabs) {
        if (page->view) { b.applyFolder(page); break; }
    }
    EndDialog(dialog, IDOK);
    return TRUE;
}
}

void Browser::startTabs() {
    pulse_bookmarks(storage, bookmarkRow, this);
    if (!privateMode && prefs.restore) pulse_restore(storage, tabRow, this);
    if (!tabs.empty()) activate(active ? active : tabs.front());
    else {
        add();
        if (*prefs.home) navigate(wide(prefs.home));
    }
}

void Browser::saveTabs(bool empty) {
    if (!storage || privateMode || !prefs.restore) return;
    std::vector<std::string> urls;
    if (!empty) for (auto& page : tabs) urls.push_back(utf8(page->committed));
    std::vector<const char*> values;
    for (auto& url : urls) values.push_back(url.c_str());
    if (!pulse_save_tabs(storage, values.data(), (int)values.size(), index(active)))
        MessageBoxW(window, L"Could not save the open tabs.", L"Pulse", MB_ICONWARNING);
}

bool Browser::bookmarked() const {
    return std::any_of(bookmarks.begin(), bookmarks.end(),
        [&](const Link& link) { return link.url == active->committed; });
}

void Browser::toggleBookmark() {
    if (privateMode || active->committed.empty()) return;
    if (!pulse_toggle_bookmark(storage, utf8(active->committed).c_str(), utf8(active->title).c_str())) {
        MessageBoxW(window, L"Could not save bookmarks.", L"Pulse", MB_ICONERROR);
        return;
    }
    bookmarks.clear();
    pulse_bookmarks(storage, bookmarkRow, this);
    redraw();
}

void Browser::toolsMenu(bool overflow) {
    HMENU menu = CreatePopupMenu();
    if (overflow) {
        for (size_t i = 0; i < bookmarks.size(); ++i) {
            wstring label;
            for (auto c : bookmarks[i].title.substr(0, 72)) {
                if (c == L'&') label += L'&';
                label += c < L' ' ? L' ' : c;
            }
            AppendMenuW(menu, MF_STRING, i+1, label.c_str());
        }
    } else {
        AppendMenuW(menu, MF_STRING, PrivateWindow, L"New private window\tCtrl+Shift+N");
        AppendMenuW(menu, closed.empty() ? MF_GRAYED : MF_STRING, Reopen, L"Reopen closed tab\tCtrl+Shift+T");
        AppendMenuW(menu, active->home ? MF_GRAYED : MF_STRING, FindPage, L"Find on page\tCtrl+F");
        AppendMenuW(menu, MF_STRING, Downloads, L"Downloads\tCtrl+J");
        AppendMenuW(menu, MF_STRING, Network, L"Network\tCtrl+Shift+E");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, ClearData, L"Clear cookies and cache…\tCtrl+Shift+Del");
        AppendMenuW(menu, privateMode ? MF_GRAYED : MF_STRING, Settings, L"Settings…\tCtrl+,");
    }
    POINT point{width-px(8), px(contentTop()-1)};
    ClientToScreen(window, &point);
    UINT id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, point.x, point.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (!id) return;
    if (!overflow) action(static_cast<Action>(id));
    else if (id <= bookmarks.size()) navigate(bookmarks[id-1].url);
}

void Browser::settings() {
    if (privateMode) return;
    struct alignas(DWORD) { DLGTEMPLATE header; WORD menu, cls, title; } dlg{};
    dlg.header.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &dlg.header, window, settingsProc, (LPARAM)this);
}

void Browser::privateWindow() {
    wchar_t exe[32768];
    DWORD n = GetModuleFileNameW(nullptr, exe, 32768);
    if (!n || n >= 32768) return;
    wstring command = L"\"" + wstring(exe) + L"\" --private";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
        MessageBoxW(window, L"Could not open a private window.", L"Pulse", MB_ICONERROR);
        return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

void Browser::applyFolder(Page tab) {
    auto current = webProfile(tab);
    if (!current) return;
    auto folder = wide(prefs.folder);
    if (folder.empty()) {
        PWSTR path = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &path))) return;
        folder = path;
        CoTaskMemFree(path);
    }
    if (FAILED(current->put_DefaultDownloadFolderPath(folder.c_str()))) {
        tab->error = L"Could not set the download folder.";
        redraw();
    }
}

void Browser::webTool(Action op) {
    if (active->home && op == FindPage) return;
    if (!active->view) {
        active->afterPrepare = op;
        prepare(active);
        return;
    }
    if (op == Downloads) {
        ComPtr<ICoreWebView2_9> view;
        if (SUCCEEDED(active->view.As(&view)) && SUCCEEDED(view->OpenDefaultDownloadDialog())) return;
    } else if (op == FindPage) {
        ComPtr<ICoreWebView2_28> view;
        ComPtr<ICoreWebView2Environment15> env;
        ComPtr<ICoreWebView2Find> find;
        ComPtr<ICoreWebView2FindOptions> options;
        active->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        if (SUCCEEDED(active->view.As(&view)) && SUCCEEDED(environment.As(&env)) &&
            SUCCEEDED(view->get_Find(&find)) && SUCCEEDED(env->CreateFindOptions(&options))) {
            options->put_FindTerm(L"");
            options->put_SuppressDefaultFindDialog(FALSE);
            options->put_ShouldHighlightAllMatches(TRUE);
            if (SUCCEEDED(find->Start(options.Get(), Callback<ICoreWebView2FindStartCompletedHandler>(
                    [](HRESULT) -> HRESULT { return S_OK; }).Get()))) return;
        }
    } else if (op == ClearData || op == HardReload) {
        if (op == ClearData && MessageBoxW(window, L"Clear cookies and cache for this profile? You may be signed out of websites.",
                        L"Clear cookies and cache", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) return;
        ComPtr<ICoreWebView2Profile2> data;
        auto current = webProfile(active);
        auto kinds = COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE;
        if (op == ClearData) kinds = static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(kinds |
            COREWEBVIEW2_BROWSING_DATA_KINDS_COOKIES | COREWEBVIEW2_BROWSING_DATA_KINDS_CACHE_STORAGE);
        auto done = [this, op, weak = std::weak_ptr<Tab>(active), navigation = active->navigationId]
                    (HRESULT result) -> HRESULT {
            if (!window) return S_OK;
            if (op == ClearData) PostMessageW(window, WM_APP + 3, SUCCEEDED(result), 0);
            else if (FAILED(result)) PostMessageW(window, CacheClearFailed, 0, 0);
            else reloadWithoutCache(weak, navigation);
            return S_OK;
        };
        if (current && SUCCEEDED(current.As(&data)) && SUCCEEDED(data->ClearBrowsingData(kinds,
            Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(done).Get()))) return;
    }
    MessageBoxW(window, L"Action unavailable. Check your WebView2 Runtime.", L"Pulse", MB_ICONWARNING);
}
