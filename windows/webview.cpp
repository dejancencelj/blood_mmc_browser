#include "pulse.h"
#include "game_gpu.h"
#include <cmath>

std::string utf8(const wstring& text) {
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                                  (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string bytes(size, '\0');
    if (size) WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                                  (int)text.size(), bytes.data(), size, nullptr, nullptr);
    return bytes;
}

wstring wide(const char* url) {
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, url, -1, nullptr, 0);
    if (!size) return {};
    wstring text(size, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, url, -1, text.data(), size);
    text.pop_back();
    return text;
}

extern "C" void pulse_load(Browser* browser, const char* url) {
    auto text = wide(url);
    if (!text.empty()) browser->navigate(text);
}

extern "C" int pulse_navigate_view(ICoreWebView2* view, const char* url) {
    // Stay in the failing tab, even if the user has since selected another.
    return SUCCEEDED(view->Navigate(wide(url).c_str()));
}

static bool connectionFailure(ICoreWebView2NavigationCompletedEventArgs* args) {
    COREWEBVIEW2_WEB_ERROR_STATUS error{};
    if (FAILED(args->get_WebErrorStatus(&error))) return false;
    switch (error) {
    // Some WebView2 builds report connection refused as UNKNOWN with no HTTP status.
    case COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN:
    case COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED:
    case COREWEBVIEW2_WEB_ERROR_STATUS_SERVER_UNREACHABLE:
    case COREWEBVIEW2_WEB_ERROR_STATUS_TIMEOUT:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CANNOT_CONNECT:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_RESET:
        return true;
    default:
        return false;
    }
}

void timing(const char* label, Clock::time_point start) {
    if (!GetEnvironmentVariableW(L"PULSE_TIMINGS", nullptr, 0)) return;
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
    auto line = std::string(label) + " " + std::to_string(us) + " us\r\n";
    OutputDebugStringA(line.c_str());
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line.data(), (DWORD)line.size(), &written, nullptr);
}

// Each getter returns memory owned by the caller, even for an empty string.
template<class Getter>
static wstring readString(Getter get) {
    LPWSTR value = nullptr;
    get(&value);
    wstring result = value ? value : L"";
    CoTaskMemFree(value);
    return result;
}

void Browser::update(Page tab) {
    if (active == tab) {
        wstring caption = tab->title + (privateMode ? L" – Pulse (Private)" : L" – Pulse");
        SetWindowTextW(window, caption.c_str());
        if (!tab->draft) showAddress();
    }
    redraw();
}

void Browser::fail(Page tab, const wchar_t* message) {
    tab->error = message;
    tab->loading = tab->preparing = false;
    tab->started = {};
    tab->pending.clear();
    tab->home = true;
    if (tab->controller) tab->controller->put_IsVisible(FALSE);
    update(tab);
}

void Browser::navigate(const wstring& url) {
    KillTimer(window, WarmTimer);
    active->started = Clock::now();
    active->pending = active->address = url;
    active->draft = false;
    active->loading = true;
    active->error.clear();
    update(active);
    SetFocus(window);
    prepare(active);
}

void Browser::loadPending(Page tab) {
    if (tab->gameScalePending) return;
    if (tab->pending.empty()) return; // Warm controller, no address submitted.
    auto url = std::move(tab->pending);
    tab->pending.clear();
    tab->home = false;
    tab->controller->put_IsVisible(active == tab);
    // Arm only Pulse's own GET. A redirect, form submission or retry cannot arm it.
    tab->wwwSource.clear();
    tab->wwwPending = true;
    if (FAILED(tab->view->Navigate(url.c_str()))) {
        tab->wwwPending = false;
        fail(tab, L"Cannot open this address.");
        return;
    }
    if (active == tab && GetFocus() != edit)
        tab->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

// WebView2 registers document-start scripts asynchronously. Wait for registration
// before the first navigation so clicking the game on a cold tab also works.
void Browser::configureGameScale(Page page) {
    if (!page->view || page->gameScalePending) return;
    if (!prefs.game_performance) {
        if (!page->gameScaleScript.empty() &&
            SUCCEEDED(page->view->RemoveScriptToExecuteOnDocumentCreated(page->gameScaleScript.c_str())))
            page->gameScaleScript.clear();
        return;
    }
    if (!page->gameScaleScript.empty()) return;
    page->gameScalePending = true;
    auto done = Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
        [this, weak = std::weak_ptr<Tab>(page)](HRESULT hr, LPCWSTR id) -> HRESULT {
            auto tab = weak.lock();
            if (!tab || !window) return S_OK;
            tab->gameScalePending = false;
            if (SUCCEEDED(hr) && id) tab->gameScaleScript = id;
            if (!prefs.game_performance) configureGameScale(tab);
            loadPending(tab);
            return S_OK;
        });
    if (FAILED(page->view->AddScriptToExecuteOnDocumentCreated(wide(pulse_game_scale_script).c_str(), done.Get())))
        page->gameScalePending = false;
}

// One browser environment per process. A burst of submissions during startup
// only navigates to the most recently submitted URL for each surviving tab.
void Browser::prepare(Page tab) {
    if (tab->view) { loadPending(tab); return; }
    if (tab->preparing) return;
    tab->preparing = true;
    if (environment) { attach(tab); return; }
    if (creating) return;
    creating = true;
    auto ready = [this](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
        creating = false;
        if (!window) return S_OK;
        if (SUCCEEDED(result)) environment = env;
        for (auto& page : tabs) {
            if (!page->preparing) continue;
            if (environment) attach(page);
            else fail(page, L"Install Microsoft Edge WebView2 Runtime and restart Pulse.");
        }
        return S_OK;
    };
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, profile.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(ready).Get());
    if (FAILED(hr)) ready(hr, nullptr);
}

void Browser::attach(Page page) {
    auto ready = [this, weak = std::weak_ptr<Tab>(page), began = Clock::now()]
                 (HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
        auto tab = weak.lock();
        if (!tab || !window) {
            if (controller) controller->Close();
            return S_OK;
        }
        tab->preparing = false;
        if (FAILED(result) || !controller || FAILED(controller->get_CoreWebView2(&tab->view))) {
            if (controller) controller->Close();
            fail(tab, L"Could not start WebView2. Check the runtime and profile directory.");
            return S_OK;
        }
        tab->controller = controller;
        controller->put_IsVisible(FALSE);
        events(tab);
        configureGameScale(tab);
        applyFolder(tab);
        layout();
        timing("prepare controller", began);
        loadPending(tab);
        if (tab == active && tab->afterPrepare != None)
            PostMessageW(window, RunAction, tab->afterPrepare, 0);
        tab->afterPrepare = None;
        return S_OK;
    };
    auto callback = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(ready);
    HRESULT hr;
    if (privateMode) {
        ComPtr<ICoreWebView2Environment10> env;
        ComPtr<ICoreWebView2ControllerOptions> options;
        if (FAILED(environment.As(&env)) || FAILED(env->CreateCoreWebView2ControllerOptions(&options)) ||
            FAILED(options->put_IsInPrivateModeEnabled(TRUE))) {
            fail(page, L"Private browsing requires a newer WebView2 Runtime.");
            return;
        }
        hr = env->CreateCoreWebView2ControllerWithOptions(window, options.Get(), callback.Get());
    } else hr = environment->CreateCoreWebView2Controller(window, callback.Get());
    if (FAILED(hr)) ready(hr, nullptr);
}

void Browser::requestFavicon(Page page) {
    ComPtr<ICoreWebView2_15> icons;
    if (FAILED(page->view.As(&icons))) return;
    const auto request = ++page->faviconRequest;
    auto uri = readString([&](LPWSTR* s) { return icons->get_FaviconUri(s); });
    if (uri.empty()) {
        page->setFavicon(nullptr);
        redraw();
        return;
    }
    // A site may change its icon several times before the first request finishes.
    auto ready = [this, weak = std::weak_ptr<Tab>(page), request](HRESULT result, IStream* png) -> HRESULT {
        auto tab = weak.lock();
        if (!tab || !window || tab->faviconRequest != request) return S_OK;
        tab->setFavicon(SUCCEEDED(result) ? png : nullptr);
        redraw();
        return S_OK;
    };
    auto callback = Callback<ICoreWebView2GetFaviconCompletedHandler>(ready);
    HRESULT hr = icons->GetFavicon(COREWEBVIEW2_FAVICON_IMAGE_FORMAT_PNG, callback.Get());
    if (FAILED(hr)) ready(hr, nullptr);
}

void Browser::events(Page page) {
    // WebView2 holds these callbacks until Close(). Keep only weak references
    // so closing a tab also releases the controller and all its event handlers.
    std::weak_ptr<Tab> weak = page;
    auto view = page->view.Get();
    ComPtr<ICoreWebView2Settings> settings;
    ComPtr<ICoreWebView2Settings4> passwordSettings;
    if (SUCCEEDED(view->get_Settings(&settings)) && SUCCEEDED(settings.As(&passwordSettings)))
        passwordSettings->put_IsPasswordAutosaveEnabled(FALSE);
    EventRegistrationToken token{};
    installAdBlock(page);
    watchNetwork(page);
    ComPtr<ICoreWebView2_15> icons;
    if (SUCCEEDED(page->view.As(&icons))) {
        icons->add_FaviconChanged(Callback<ICoreWebView2FaviconChangedEventHandler>(
            [this, weak](ICoreWebView2*, IUnknown*) -> HRESULT {
                if (auto tab = weak.lock()) requestFavicon(tab);
                return S_OK;
            }).Get(), &token);
    }
    view->add_ContentLoading(Callback<ICoreWebView2ContentLoadingEventHandler>(
        [this, weak](ICoreWebView2*, ICoreWebView2ContentLoadingEventArgs* args) -> HRESULT {
            auto tab = weak.lock();
            UINT64 id = 0;
            if (tab && SUCCEEDED(args->get_NavigationId(&id)) && id == tab->navigationId) {
                ++tab->faviconRequest;
                tab->setFavicon(nullptr);
                redraw();
            }
            return S_OK;
        }).Get(), &token);
    view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
        [this, weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
            auto tab = weak.lock();
            if (!tab) return S_OK;
            auto url = readString([&](LPWSTR* s) { return args->get_Uri(s); });
            if (!pulse_allowed(utf8(url).c_str())) {
                args->put_Cancel(TRUE);
                return S_OK;
            }
            args->get_NavigationId(&tab->navigationId);
            tab->networkStatus.clear();
            tab->wwwSource = tab->wwwPending ? url : L"";
            tab->wwwPending = false;
            setAdSite(tab, url);
            tab->blocked = 0;
            if (!tab->draft) tab->address = url;
            if (!tab->loading) tab->started = Clock::now();
            tab->loading = true;
            update(tab);
            return S_OK;
        }).Get(), &token);
    view->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>(
        [this, weak](ICoreWebView2* v, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
            if (auto tab = weak.lock()) {
                auto url = readString([&](LPWSTR* s) { return v->get_Source(s); });
                if (!tab->draft) tab->address = url;
                tab->committed = pulse_valid_url(utf8(url).c_str()) ? url : L"";
                update(tab);
            }
            return S_OK;
        }).Get(), &token);
    view->add_HistoryChanged(Callback<ICoreWebView2HistoryChangedEventHandler>(
        [this, weak](ICoreWebView2* v, IUnknown*) -> HRESULT {
            if (auto tab = weak.lock()) {
                BOOL back = FALSE, forward = FALSE;
                v->get_CanGoBack(&back);
                v->get_CanGoForward(&forward);
                tab->back = back != FALSE;
                tab->forward = forward != FALSE;
                redraw();
            }
            return S_OK;
        }).Get(), &token);
    view->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
        [this, weak](ICoreWebView2* v, IUnknown*) -> HRESULT {
            if (auto tab = weak.lock()) {
                auto title = readString([&](LPWSTR* s) { return v->get_DocumentTitle(s); });
                tab->title = title.empty() ? L"Pulse" : title;
                update(tab);
            }
            return S_OK;
        }).Get(), &token);
    view->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [this, weak](ICoreWebView2* v, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
            if (auto tab = weak.lock()) {
                // A cancelled load can finish after the next site has started.
                UINT64 completed = 0;
                args->get_NavigationId(&completed);
                if (completed != tab->navigationId) return S_OK;
                if (tab->started != Clock::time_point{}) timing("navigation to load-finished", tab->started);
                tab->started = {};
                tab->loading = false;
                auto url = readString([&](LPWSTR* s) { return v->get_Source(s); });
                if (!tab->draft) tab->address = url;
                if (!url.empty()) setAdSite(tab, url);
                BOOL success = FALSE;
                args->get_IsSuccess(&success);
                int status = 0;
                ComPtr<ICoreWebView2NavigationCompletedEventArgs2> details;
                if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&details)))) details->get_HttpStatusCode(&status);
                wstring original;
                original.swap(tab->wwwSource);
                if (!success && !status && !original.empty() && connectionFailure(args) &&
                    pulse_retry_www(v, utf8(original).c_str())) return S_OK;
                if (success && !tab->favicon) requestFavicon(tab);
                if (!privateMode && success && (!status || (status >= 200 && status < 400))) {
                    auto title = readString([&](LPWSTR* s) { return v->get_DocumentTitle(s); });
                    historyWriteFailed = !pulse_record(historyPath.c_str(), utf8(url).c_str(), utf8(title).c_str());
                }
                update(tab);
            }
            return S_OK;
        }).Get(), &token);
    view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
        [this, weak](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
            args->put_Handled(TRUE);
            BOOL gesture = FALSE;
            args->get_IsUserInitiated(&gesture);
            if (!gesture || weak.expired()) return S_OK;
            auto url = readString([&](LPWSTR* s) { return args->get_Uri(s); });
            if (pulse_allowed(utf8(url).c_str())) {
                popups.push_back(url);
                PostMessageW(window, OpenPopup, 0, 0);
            }
            return S_OK;
        }).Get(), &token);
    page->controller->add_AcceleratorKeyPressed(Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
        [this, weak](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT {
            COREWEBVIEW2_KEY_EVENT_KIND kind{};
            UINT key = 0;
            args->get_KeyEventKind(&kind);
            args->get_VirtualKey(&key);
            if (kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN &&
                kind != COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN) return S_OK;
            Action op = shortcut(key);
            // Use WebView2's own find box and accelerators when the document has focus.
            if (op == FindPage) return S_OK;
            if (op != None && weak.lock() == active) {
                args->put_Handled(TRUE);
                // WebView2 does not permit synchronous browser calls here.
                PostMessageW(window, RunAction, op, 0);
            }
            return S_OK;
        }).Get(), &token);
}

void Browser::action(Action op) {
    if (!active) return;
    switch (op) {
    case Address: selectAddress(); return;
    case NewTab:
        add();
        if (*prefs.home) navigate(wide(prefs.home));
        return;
    case Home:
        if (*prefs.home) navigate(wide(prefs.home));
        else if (active->home) selectAddress();
        else add();
        return;
    case Bookmark: toggleBookmark(); return;
    case Reopen:
        if (!closed.empty()) {
            auto url = closed.back();
            closed.pop_back();
            add();
            navigate(url);
        }
        return;
    case Menu: toolsMenu(false); return;
    case PrivateWindow: privateWindow(); return;
    case Settings: settings(); return;
    case Downloads: case FindPage: case ClearData: case HardReload: webTool(op); return;
    case CloseTab: close(active); return;
    case ToggleAds: toggleAds(); return;
    case History: showHistory(); return;
    case Network: showNetwork(); return;
    case Passwords: showPasswords(); return;
    case Next: case Previous:
        activate(tabs[pulse_cycle(index(active), count(), op == Next ? 1 : -1)]);
        return;
    case Submit:
        if (!pulse_submit(this, utf8(active->address).c_str(), prefs.engine)) {
            active->error = L"Invalid address";
            selectAddress();
            redraw();
        }
        return;
    default: break;
    }
    auto view = active->view.Get();
    if (op == Stop) {
        active->wwwPending = false;
        active->wwwSource.clear();
        active->pending.clear();
        active->loading = false;
        active->error.clear();
        if (view && !active->home) {
            view->Stop();
            active->address = readString([&](LPWSTR* s) { return view->get_Source(s); });
            active->draft = false;
        }
        update(active);
    }
    if (!view || active->home) return;
    switch (op) {
    case Back: if (active->back) view->GoBack(); break;
    case Forward: if (active->forward) view->GoForward(); break;
    case Reload: view->Reload(); break;
    case ZoomIn: case ZoomOut: case ResetZoom: {
        double factor = 1;
        active->controller->get_ZoomFactor(&factor);
        int delta = op == ZoomIn ? 10 : op == ZoomOut ? -10 : 0;
        active->controller->put_ZoomFactor(pulse_zoom((int)std::round(factor*100), delta) / 100.0);
        break;
    }
    default: break;
    }
    active->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}
