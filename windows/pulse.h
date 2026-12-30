#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>
#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "state.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using std::wstring;

extern "C" int pulse_cycle(int index, int count, int step);
extern "C" int pulse_zoom(int level, int delta);
extern "C" int pulse_submit(void* window, const char* text, int engine);
extern "C" int pulse_retry_www(ICoreWebView2* view, const char* url);
extern "C" int pulse_allowed(const char* url);
extern "C" int pulse_record(const char* path, const char* url, const char* title);
extern "C" int pulse_history(void* list, const char* path);
extern "C" int pulse_clear_history(const char* path);

enum Action { None, NewTab, CloseTab, Next, Previous, Address, Submit,
              Back, Forward, Reload, Stop, ZoomIn, ZoomOut, ResetZoom, ToggleAds, History, Passwords,
              Bookmark, Reopen, Downloads, FindPage, PrivateWindow, ClearData, Settings, Home, Menu,
              HardReload, Network };
constexpr UINT RunAction = WM_APP + 1;
constexpr UINT OpenPopup = WM_APP + 2;
constexpr UINT CacheClearFailed = WM_APP + 4;
constexpr UINT_PTR WarmTimer = 1;
constexpr UINT_PTR VaultTimer = 2;
Action shortcut(UINT key);
std::string utf8(const wstring& text);
wstring wide(const char* text);
void timing(const char* label, Clock::time_point start);

struct Tab {
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
    wstring title = L"New tab";
    wstring address, pending, error, committed;
    bool deferred = false;
    Action afterPrepare = None;
    wstring site;
    UINT64 navigationId = 0;
    wstring gameScaleScript;
    bool gameScalePending = false;
    std::unordered_map<wstring, int> networkStatus;
    UINT64 faviconRequest = 0;
    HICON favicon = nullptr;
    void setFavicon(IStream* png);
    bool wwwPending = false;
    wstring wwwSource;
    unsigned blocked = 0;
    bool filterReady = false, blockAds = true;
    bool draft = false, preparing = false, home = true, loading = false;
    bool back = false, forward = false;
    Clock::time_point started{};
    ~Tab() {
        if (controller) controller->Close();
        if (favicon) DestroyIcon(favicon);
    }
};

using Page = std::shared_ptr<Tab>;
struct Link { wstring url, title; };
struct GameArt;

struct Browser {
    HWND window = nullptr, edit = nullptr, toolbarTips = nullptr;
    HWND network = nullptr;
    HFONT font = nullptr;
    HBRUSH field = CreateSolidBrush(RGB(20,22,28));
    UINT dpi = 96;
    int width = 0, height = 0, first = 0, dragStart = 0;
    bool dragging = false, changingText = false, creating = false, painted = false;
    bool overSidebar = false;
    std::shared_ptr<GameArt> gameArt;
    int hotGame = -1, focusedGame = -1, gameRow = 0;
    Clock::time_point start = Clock::now();
    std::vector<Page> tabs;
    Page active, pressed;
    std::weak_ptr<Tab> warm;
    std::vector<wstring> popups;
    ComPtr<ICoreWebView2Environment> environment;
    wstring profile;
    bool privateMode = false;
    PulseState* storage = nullptr;
    PulsePrefs prefs{};
    std::vector<Link> bookmarks;
    std::vector<wstring> closed;
    std::vector<wstring> privateExceptions;
    wstring adSettings;
    std::string historyPath;
    bool historyWriteFailed = false;
    wstring vaultPath;
    int vaultState = 0;
    bool vaultBusy = false;
    Clock::time_point nextReminder{};

    ~Browser() { pulse_state_close(storage); DeleteObject(font); DeleteObject(field); }
    int px(int value) const { return MulDiv(value, dpi, 96); }
    static constexpr int tabsHeight = 39, toolbarHeight = 82;
    int contentTop() const { return toolbarHeight + (prefs.tabs_left ? 0 : tabsHeight); }
    int count() const { return static_cast<int>(tabs.size()); }
    int index(const Page& page) const {
        return static_cast<int>(std::find(tabs.begin(), tabs.end(), page) - tabs.begin());
    }
    void redraw() { InvalidateRect(window, nullptr, FALSE); }
    void setFont();
    void layout();
    void paint(HDC dc);
    void showAddress();
    void selectAddress();
    void changed();
    void activate(Page page);
    void add();
    void close(Page page);
    void startTabs();
    void saveTabs(bool empty = false);
    void toggleBookmark();
    bool bookmarked() const;
    void toolsMenu(bool overflow);
    void privateWindow();
    void settings();
    void webTool(Action op);
    void applyFolder(Page tab);
    void action(Action op);
    void navigate(const wstring& address);
    void prepare(Page page);
    void attach(Page page);
    void loadPending(Page page);
    void configureGameScale(Page page);
    void fail(Page page, const wchar_t* message);
    void events(Page page);
    void requestFavicon(Page page);
    void installAdBlock(Page page);
    void setAdSite(Page page, const wstring& url);
    void toggleAds();
    void showHistory();
    void showNetwork();
    void watchNetwork(Page page);
    void showPasswords();
    void checkPasswords();
    void styleAds(Page page);
    void update(Page page);
    LRESULT message(UINT msg, WPARAM w, LPARAM l);
    static LRESULT CALLBACK dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l);
};
