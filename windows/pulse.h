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
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using std::wstring;

extern "C" int pulse_cycle(int index, int count, int step);
extern "C" int pulse_zoom(int level, int delta);
extern "C" int pulse_submit(void* window, const char* text);
extern "C" int pulse_allowed(const char* url);
extern "C" int pulse_record(const char* path, const char* url, const char* title);
extern "C" int pulse_history(void* list, const char* path);
extern "C" int pulse_clear_history(const char* path);

enum Action { None, NewTab, CloseTab, Next, Previous, Address, Submit,
              Back, Forward, Reload, Stop, ZoomIn, ZoomOut, ResetZoom, ToggleAds, History, Passwords };
constexpr UINT RunAction = WM_APP + 1;
constexpr UINT OpenPopup = WM_APP + 2;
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
    wstring address, pending, error;
    wstring site;
    UINT64 navigationId = 0;
    unsigned blocked = 0;
    bool filterReady = false, blockAds = true;
    bool draft = false, preparing = false, home = true, loading = false;
    bool back = false, forward = false;
    Clock::time_point started{};
    ~Tab() { if (controller) controller->Close(); }
};

using Page = std::shared_ptr<Tab>;

struct Browser {
    HWND window = nullptr, edit = nullptr;
    HFONT font = nullptr;
    HBRUSH field = CreateSolidBrush(RGB(20,22,28));
    UINT dpi = 96;
    int width = 0, height = 0, first = 0, dragStart = 0;
    bool dragging = false, changingText = false, creating = false, painted = false;
    Clock::time_point start = Clock::now();
    std::vector<Page> tabs;
    Page active, pressed;
    std::weak_ptr<Tab> warm;
    std::vector<wstring> popups;
    ComPtr<ICoreWebView2Environment> environment;
    wstring profile;
    wstring adSettings;
    std::string historyPath;
    bool historyWriteFailed = false;
    wstring vaultPath;
    int vaultState = 0;
    bool vaultBusy = false;
    Clock::time_point nextReminder{};

    ~Browser() { DeleteObject(font); DeleteObject(field); }
    int px(int value) const { return MulDiv(value, dpi, 96); }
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
    void action(Action op);
    void navigate(const wstring& address);
    void prepare(Page page);
    void attach(Page page);
    void loadPending(Page page);
    void fail(Page page, const wchar_t* message);
    void events(Page page);
    void installAdBlock(Page page);
    void setAdSite(Page page, const wstring& url);
    void toggleAds();
    void showHistory();
    void showPasswords();
    void checkPasswords();
    void styleAds(Page page);
    void update(Page page);
    LRESULT message(UINT msg, WPARAM w, LPARAM l);
    static LRESULT CALLBACK dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l);
};
