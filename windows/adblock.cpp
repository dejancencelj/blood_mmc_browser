#include "pulse.h"
#include <string_view>

namespace {
using View = std::wstring_view;

// build.ps1 validates and sorts the ASCII DNS names in ordinal order.
constexpr View rules[] = {
#include "ad-domains.inc"
};

View hostOf(View url) {
    // WebView2 supplies normalized HTTP(S) URIs. Isolate the authority before
    // checking labels, so a filter name in a path, query or login never matches.
    const auto scheme = url.find(L"://");
    if (scheme == View::npos) return {};
    auto name = url.substr(0, scheme);
    if (name != L"https" && name != L"http") return {};
    url.remove_prefix(scheme+3);
    auto host = url.substr(0, url.find_first_of(L"/?#"));
    auto at = host.rfind(L'@');
    if (at != View::npos) host.remove_prefix(at+1);
    if (!host.empty() && host.front() == L'[') {
        auto end = host.find(L']');
        if (end == View::npos) return {};
        return host.substr(1, end-1);
    }
    host = host.substr(0, host.find(L':'));
    while (!host.empty() && host.back() == L'.') host.remove_suffix(1);
    return host;
}

bool adHost(View host) {
    while (!host.empty()) {
        auto dot = host.find(L'.');
        if (dot == View::npos) break;
        if (std::binary_search(std::begin(rules), std::end(rules), host)) return true;
        host.remove_prefix(dot + 1);
    }
    return false;
}

bool adPath(View url) {
    auto path = url.substr(url.find(L"://")+3);
    auto slash = path.find_first_of(L"/?#");
    if (slash == View::npos || path[slash] != L'/') return false;
    path.remove_prefix(slash);
    path = path.substr(0, path.find_first_of(L"?#"));
    auto file = path.substr(path.rfind(L'/')+1);
    return file == L"ads.js" || file == L"adsbygoogle.js" || file == L"adserver.js" ||
           file == L"prebid.js" || file == L"show_ads.js" ||
           path.find(L"/ads/banner") != View::npos ||
           path.find(L"/pagead/ads") != View::npos ||
           path.find(L"/adserver/serve/") != View::npos;
}

bool shouldBlock(View url, View site, COREWEBVIEW2_WEB_RESOURCE_CONTEXT context) {
    auto host = hostOf(url);
    if (host.empty()) return false;
    if (host != site && adHost(host)) return true;
    // Do not match article URLs, form submissions, video streams or API data
    // just because their paths resemble banner or script filenames.
    return (context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_SCRIPT ||
            context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_IMAGE ||
            context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_STYLESHEET) && adPath(url);
}

constexpr wchar_t hideAds[] = LR"JS((() => {
    if (!document.head || document.getElementById('pulse-adblock-style')) return;
    const style = document.createElement('style');
    style.id = 'pulse-adblock-style';
    style.textContent = 'ins.adsbygoogle, [id^="div-gpt-ad-"], [id^="google_ads_iframe_"], ' +
        '[data-ad-client][data-ad-slot], .ad-slot, .ad-banner, .advertisement, ' +
        '.ad-container, .taboola-ad, .OUTBRAIN[data-widget-id] { display: none !important; }';
    document.head.appendChild(style);
})())JS";
constexpr wchar_t showAds[] = LR"JS(document.querySelector('style#pulse-adblock-style')?.remove())JS";
}

void Browser::setAdSite(Page page, const wstring& url) {
    auto host = hostOf(url);
    if (page->site == host) return;
    page->site.assign(host);
    page->blockAds = !host.empty() && (privateMode ?
        std::find(privateExceptions.begin(), privateExceptions.end(), page->site) == privateExceptions.end() :
        !GetPrivateProfileIntW(L"exceptions", page->site.c_str(), 0, adSettings.c_str()));
}

void Browser::styleAds(Page page) {
    if (!page->view || page->home || !page->filterReady) return;
    page->view->ExecuteScript(page->blockAds ? hideAds : showAds, nullptr);
}

void Browser::toggleAds() {
    if (!active || active->home || !active->filterReady || active->site.empty()) return;
    const bool enable = !active->blockAds;
    const auto site = active->site;
    if (privateMode) {
        if (enable) privateExceptions.erase(std::remove(privateExceptions.begin(), privateExceptions.end(), site), privateExceptions.end());
        else privateExceptions.push_back(site);
    } else if (!WritePrivateProfileStringW(L"exceptions", site.c_str(),
                                    enable ? nullptr : L"1", adSettings.c_str())) {
        MessageBoxW(window, L"Could not save this site's AdBlock setting.", L"Pulse", MB_ICONWARNING);
        return;
    }
    for (auto& page : tabs) {
        if (page->site != site) continue;
        page->blockAds = enable;
        page->blocked = 0;
        if (page != active) styleAds(page);
    }
    redraw();
    active->view->Reload();
}

void Browser::installAdBlock(Page page) {
    auto view = page->view.Get();
    // Scope requests to this document and its frames. Shared/service workers
    // may belong to a different tab, with different site exceptions.
    ComPtr<ICoreWebView2_22> modern;
    HRESULT filter = page->view.As(&modern);
    if (SUCCEEDED(filter)) {
        filter = modern->AddWebResourceRequestedFilterWithRequestSourceKinds(
            L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL,
            COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_DOCUMENT);
    }
    if (FAILED(filter)) {
        filter = view->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    }
    if (FAILED(filter)) return;

    std::weak_ptr<Tab> weak = page;
    EventRegistrationToken token{};
    auto intercept = [this, weak](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
        auto tab = weak.lock();
        if (!tab || !tab->blockAds || tab->site.empty() || !environment) return S_OK;
        ComPtr<ICoreWebView2WebResourceRequest> request;
        COREWEBVIEW2_WEB_RESOURCE_CONTEXT context{};
        if (FAILED(args->get_ResourceContext(&context)) ||
            FAILED(args->get_Request(&request)) || !request) return S_OK;
        LPWSTR url = nullptr;
        if (FAILED(request->get_Uri(&url)) || !url) return S_OK;
        bool block = shouldBlock(url, tab->site, context);
        CoTaskMemFree(url);
        if (!block) return S_OK;

        ComPtr<ICoreWebView2WebResourceResponse> response;
        if (SUCCEEDED(environment->CreateWebResourceResponse(nullptr, 403, L"Blocked by Pulse",
            L"Cache-Control: no-store\r\nContent-Type: text/plain\r\n", &response)) &&
            response && SUCCEEDED(args->put_Response(response.Get()))) {
            ++tab->blocked;
            if (active == tab) {
                RECT button{width-px(165), px(45), width-px(49), px(83)};
                InvalidateRect(window, &button, FALSE);
            }
        }
        return S_OK;
    };
    page->filterReady = SUCCEEDED(view->add_WebResourceRequested(
        Callback<ICoreWebView2WebResourceRequestedEventHandler>(intercept).Get(), &token));

    ComPtr<ICoreWebView2_2> v2;
    if (SUCCEEDED(page->view.As(&v2))) {
        v2->add_DOMContentLoaded(Callback<ICoreWebView2DOMContentLoadedEventHandler>(
            [this, weak](ICoreWebView2*, ICoreWebView2DOMContentLoadedEventArgs*) -> HRESULT {
                if (auto tab = weak.lock(); tab && tab->blockAds) styleAds(tab);
                return S_OK;
            }).Get(), &token);
    }
}
