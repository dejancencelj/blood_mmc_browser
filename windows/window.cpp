#include "pulse.h"
#include <windowsx.h>
#include <shellapi.h>
#include <objidl.h>
using std::min;
using std::max;
#pragma warning(push)
#pragma warning(disable: 4458) // Windows SDK 10.0.19041 GDI+ headers
#include <gdiplus.h>
#pragma warning(pop)

namespace {
constexpr int barHeight = 121, linkWidth = 136;
int linkSlots(int width) { return std::max(0, (width - 249) / linkWidth); }
struct Strip {
    static constexpr int plusWidth = 36;
    int width, slots, size, plusX;
    explicit Strip(const Browser& b) {
        width = MulDiv(b.width, 96, b.dpi);
        const int space = max(1, width - 16 - plusWidth);
        slots = max(1, space / 116);
        const int visible = min(slots, b.count());
        size = min(220, space / max(1, visible));
        plusX = left(visible) + plusWidth / 2;
    }
    int left(int slot) const { return 8 + slot * size; }
    int hit(int x) const { return x < 8 ? -1 : (x - 8) / size; }
    bool onPlus(int x, int y) const {
        return x >= plusX - plusWidth / 2 && x < plusX + plusWidth / 2 && y >= 5 && y < 39;
    }
};

bool down(UINT key) { return (GetKeyState(key) & 0x8000) != 0; }

LRESULT CALLBACK editProc(HWND edit, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto b = reinterpret_cast<Browser*>(data);
    if (msg == WM_KEYDOWN && w == 'A' && down(VK_CONTROL)) {
        SendMessageW(edit, EM_SETSEL, 0, -1);
        return 0;
    }
    if (msg == WM_CHAR && (w == 1 || w == 13 || w == 27)) return 0;
    LRESULT result = DefSubclassProc(edit, msg, w, l);
    if (msg == WM_PAINT && !GetWindowTextLengthW(edit)) {
        HDC dc = GetDC(edit);
        RECT rect;
        GetClientRect(edit, &rect);
        rect.left += b->px(3);
        auto prev = SelectObject(dc, b->font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(149,157,175));
        DrawTextW(dc, L"Search or enter a web address", -1, &rect,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, prev);
        ReleaseDC(edit, dc);
    }
    return result;
}
}

Action shortcut(UINT key) {
    if (down(VK_CONTROL) && !down(VK_MENU)) {
        switch (key) {
        case 'A': return down(VK_SHIFT) ? ToggleAds : None;
        case 'L': return Address;
        case 'H': return History;
        case 'P': return down(VK_SHIFT) ? Passwords : None;
        case 'T': return down(VK_SHIFT) ? Reopen : NewTab;
        case 'D': return Bookmark;
        case 'J': return Downloads;
        case 'F': return FindPage;
        case 'N': return down(VK_SHIFT) ? PrivateWindow : None;
        case VK_DELETE: return down(VK_SHIFT) ? ClearData : None;
        case VK_OEM_COMMA: return Settings;
        case 'W': return CloseTab;
        case 'R': return Reload;
        case VK_TAB: return down(VK_SHIFT) ? Previous : Next;
        case VK_ADD: case VK_OEM_PLUS: return ZoomIn;
        case VK_SUBTRACT: case VK_OEM_MINUS: return ZoomOut;
        case VK_NUMPAD0: case '0': return ResetZoom;
        }
    }
    if (down(VK_MENU) && key == VK_LEFT) return Back;
    if (down(VK_MENU) && key == VK_RIGHT) return Forward;
    if (down(VK_MENU) && key == VK_HOME) return Home;
    if (key == VK_F5) return Reload;
    if (key == VK_ESCAPE) return Stop;
    return None;
}

void Browser::setFont() {
    HFONT old = font;
    font = CreateFontW(-px(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
    SendMessageW(edit, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    if (old) DeleteObject(old);
}

void Browser::layout() {
    RECT rc;
    GetClientRect(window, &rc);
    width = rc.right;
    height = rc.bottom;
    int top = px(barHeight);
    MoveWindow(edit, px(143), px(53), max(1, width - px(400)), px(22), TRUE);
    RECT bounds{0, top, width, max(top, height)};
    for (auto& page : tabs)
        if (page->controller) page->controller->put_Bounds(bounds);
    int slots = Strip(*this).slots;
    if (active) {
        int selected = index(active);
        first = std::clamp(first, selected - slots + 1, selected);
        first = std::clamp(first, 0, max(0, count() - slots));
    }
    redraw();
}

void Browser::showAddress() {
    // Title and history notifications should not move the caret in the edit box.
    if (GetWindowTextLengthW(edit) == (int)active->address.size()) {
        wstring old(active->address.size()+1, 0);
        old.resize(GetWindowTextW(edit, old.data(), (int)old.size()));
        if (old == active->address) return;
    }
    changingText = true;
    SetWindowTextW(edit, active->address.c_str());
    changingText = false;
}

void Browser::selectAddress() {
    SetFocus(edit);
    SendMessageW(edit, EM_SETSEL, 0, -1);
}

void Browser::changed() {
    if (changingText || !active) return;
    wstring text(GetWindowTextLengthW(edit) + 1, 0);
    text.resize(GetWindowTextW(edit, text.data(), (int)text.size()));
    active->address = std::move(text);
    active->draft = true;
    active->error.clear();
    if (!active->address.empty() && !active->view && !active->preparing && warm.lock() != active) {
        warm = active;
        SetTimer(window, WarmTimer, 32, nullptr);
    }
    redraw();
}

void Browser::activate(Page page) {
    if (active && active->controller) active->controller->put_IsVisible(FALSE);
    active = page;
    if (page->deferred) {
        page->deferred = false;
        navigate(page->committed);
    }
    layout();
    update(page);
    if (page->draft) showAddress();
    if (page->controller && !page->home) page->controller->put_IsVisible(TRUE);
    if (page->home || page->draft) selectAddress();
    else page->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

void Browser::add() {
    tabs.push_back(std::make_shared<Tab>());
    activate(tabs.back());
}

void Browser::close(Page page) {
    if (count() == 1) { saveTabs(true); DestroyWindow(window); return; }
    if (!page->committed.empty()) {
        if (closed.size() == 25) closed.erase(closed.begin());
        closed.push_back(page->committed);
    }
    int i = index(page);
    tabs.erase(tabs.begin() + i);
    if (page == active) activate(tabs[min(i, count()-1)]);
    else layout();
}

void Browser::paint(HDC dest) {
    using namespace Gdiplus;
    if (!active || width <= 0 || height <= 0) return;
    const Strip strip(*this);
    RECT clip{};
    GetClipBox(dest, &clip);
    const int h = active->home && clip.bottom > px(barHeight) ? height : min(height, px(barHeight));
    HDC dc = CreateCompatibleDC(dest);
    HBITMAP buffer = CreateCompatibleBitmap(dest, width, h);
    auto previous = SelectObject(dc, buffer);
    {
        Graphics g(dc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        float scale = dpi / 96.f;
        g.ScaleTransform(scale, scale);
        const int W = strip.width;
        const Color ink(245,246,250), muted(172,181,201), dim(107,114,133);
        const Color accent(255,96,120), bar(36,39,48);
        auto fill = [&](Color color, int x, int y, int w, int hh, int radius = 0) {
            SolidBrush brush(color);
            if (!radius) { g.FillRectangle(&brush, x, y, w, hh); return; }
            int d = 2 * radius;
            GraphicsPath path;
            path.AddArc(x, y, d, d, 180, 90);
            path.AddArc(x+w-d, y, d, d, 270, 90);
            path.AddArc(x+w-d, y+hh-d, d, d, 0, 90);
            path.AddArc(x, y+hh-d, d, d, 90, 90);
            path.CloseFigure();
            g.FillPath(&brush, &path);
        };
        auto text = [&](const wstring& s, Color color, int x, int y, int w, int hh,
                        int size, bool center = true, bool bold = false) {
            Font f(L"Segoe UI", (REAL)size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
            StringFormat fmt;
            fmt.SetAlignment(center ? StringAlignmentCenter : StringAlignmentNear);
            fmt.SetLineAlignment(StringAlignmentCenter);
            fmt.SetTrimming(StringTrimmingEllipsisCharacter);
            fmt.SetFormatFlags(StringFormatFlagsNoWrap);
            SolidBrush brush(color);
            g.DrawString(s.c_str(), (int)s.size(), &f, RectF((REAL)x,(REAL)y,(REAL)w,(REAL)hh), &fmt, &brush);
        };
        g.Clear(Color(21,23,30));
        fill(Color(16,17,23), 0, 0, W+1, 39);
        POINT mouse{};
        GetCursorPos(&mouse);
        ScreenToClient(window, &mouse);
        int mx = MulDiv(mouse.x, 96, dpi), my = MulDiv(mouse.y, 96, dpi);
        for (int i = first; i < min(count(), first+strip.slots); ++i) {
            int x = strip.left(i-first), tw = strip.size - 2;
            auto& tab = tabs[i];
            bool current = active == tab;
            if (current || (mx >= x && mx < x+tw && my >= 0 && my < 39)) {
                Color bg = current ? bar : Color(29,31,40);
                fill(bg, x, 5, tw, 40, 9);
                if (current) fill(accent, x+8, 5, tw-16, 2, 1);
                if (mx > x+tw-29 && mx < x+tw && my >= 5 && my < 39)
                    fill(Color(66,71,84), x+tw-28, 12, 22, 22, 6);
            }
            text(tab->error.empty() ? tab->title : tab->error, current ? ink : muted,
                 x+10, 5, tw-41, 34, 13, false);
            Pen closePen(current ? ink : muted, 1.4f);
            g.DrawLine(&closePen, x+tw-21, 19, x+tw-13, 27);
            g.DrawLine(&closePen, x+tw-21, 27, x+tw-13, 19);
        }
        if (strip.onPlus(mx, my)) fill(Color(66,71,84), strip.plusX-15, 7, 30, 30, 8);
        Pen tabPlus(ink, 1.8f);
        g.DrawLine(&tabPlus, strip.plusX-7, 22, strip.plusX+7, 22);
        g.DrawLine(&tabPlus, strip.plusX, 15, strip.plusX, 29);
        fill(bar, 0, 39, W+1, barHeight-39);
        fill(Color(29,31,40), 0, 88, W+1, 33);
        auto item = [&](const wstring& label, int x, int w, Color color, int size = 13) {
            if (mx >= x && mx < x+w && my >= 88 && my < barHeight)
                fill(Color(59,64,76), x, 91, w-2, 27, 6);
            text(label, color, x+4, 90, w-8, 28, size);
        };
        item(L"Home", 6, 56, muted);
        const bool saved = bookmarked();
        item(saved ? L"★" : L"☆", 62, 36, privateMode || active->committed.empty() ? dim : saved ? accent : muted, 20);
        const int slots = linkSlots(W - (privateMode ? 68 : 0));
        int shown = min(slots, (int)bookmarks.size());
        for (int i = 0; i < shown; ++i)
            item(bookmarks[i].title, 98+i*linkWidth, linkWidth, ink);
        if (shown < (int)bookmarks.size()) item(L"»", 98+shown*linkWidth, 32, muted, 18);
        if (privateMode) text(L"Private", accent, W-186, 90, 66, 28, 13, true, true);
        item(L"Downloads", W-119, 80, muted);
        item(L"···", W-39, 36, ink, 21);
        for (int x : {26, 64, 102, W-218, W-180, W-26})
            if (abs(mx-x) <= 17 && my >= 47 && my <= 81)
                fill(Color(66,71,84), x-17, 47, 34, 34, 8);
        auto arrow = [&](int x, int direction, bool enabled) {
            Pen pen(enabled ? ink : dim, 1.8f);
            g.DrawLine(&pen, x-8, 64, x+8, 64);
            for (int sign : {-1,1})
                g.DrawLine(&pen, x+direction*8, 64, x+direction, 64+sign*7);
        };
        arrow(26, -1, active->back);
        arrow(64, 1, active->forward);
        Pen refresh(ink, 1.8f);
        if (active->loading) {
            g.DrawLine(&refresh, 96,58,108,70);
            g.DrawLine(&refresh, 96,70,108,58);
        } else {
            g.DrawArc(&refresh, 94, 56, 16, 16, 5, 314);
            g.DrawLine(&refresh, 109, 52, 109, 59);
            g.DrawLine(&refresh, 102, 59, 109, 59);
        }
        Pen plus(accent, 2.f);
        g.DrawLine(&plus, W-34,64,W-18,64);
        g.DrawLine(&plus, W-26,56,W-26,72);
        Pen clockPen(ink, 1.7f);
        g.DrawEllipse(&clockPen, W-189, 55, 18, 18);
        g.DrawLine(&clockPen, W-180, 58, W-180, 64);
        g.DrawLine(&clockPen, W-180, 64, W-175, 67);
        Pen keyPen(vaultState ? accent : ink, 1.8f);
        g.DrawEllipse(&keyPen, W-228, 59, 10, 10);
        g.DrawLine(&keyPen, W-218, 64, W-208, 64);
        g.DrawLine(&keyPen, W-209, 64, W-209, 69);
        g.DrawLine(&keyPen, W-213, 64, W-213, 67);
        if (vaultState) text(L"!", accent, W-214, 45, 12, 16, 13, true, true);
        fill(GetFocus() == edit || !active->error.empty() ? accent : Color(57,62,75),
             126, 46, W-368, 36, 18);
        fill(Color(20,22,28), 127, 47, W-370, 34, 17);
        if (active->loading) fill(accent, 143, 80, (W-402)/3, 2, 1);
        const int ax = W-156;
        const bool available = !active->home && active->filterReady && !active->site.empty();
        const bool enabled = available && active->blockAds;
        const bool hover = available && mx >= ax && mx < W-50 && my >= 46 && my <= 82;
        fill(hover ? Color(67,71,84) : enabled ? Color(65,40,52) : Color(29,31,40),
             ax, 47, 106, 34, 10);
        const Color state = enabled ? Color(255,131,150) : available ? muted : dim;
        Pen shield(state, 1.65f);
        shield.SetLineJoin(LineJoinRound);
        Point outline[] = {{ax+17,55},{ax+24,58},{ax+23,66},{ax+21,70},{ax+17,73},
                           {ax+13,70},{ax+11,66},{ax+10,58},{ax+17,55}};
        g.DrawLines(&shield, outline, 9);
        if (enabled) {
            g.DrawLine(&shield, ax+14,63,ax+16,66);
            g.DrawLine(&shield, ax+16,66,ax+21,61);
        } else if (available) g.DrawLine(&shield, ax+9,72,ax+25,56);
        wstring label = L"AdBlock";
        if (available) label += enabled ? (active->blocked > 999 ? L" 999+" : L" " + std::to_wstring(active->blocked)) : L" off";
        else if (!active->home && !active->filterReady) label = L"Unavailable";
        text(label, state, ax+28, 47, 77, 34, 12, false, true);
        if (h > px(barHeight)) {
            int y = (MulDiv(height, 96, dpi) + barHeight) / 2 - 20;
            int x = W/2 - 98;
            Pen pulse(accent, 4.f);
            pulse.SetLineJoin(LineJoinRound);
            pulse.SetStartCap(LineCapRound);
            pulse.SetEndCap(LineCapRound);
            Point points[] = {{x,y+3},{x+12,y+3},{x+20,y-16},{x+32,y+18},{x+40,y+3},{x+52,y+3}};
            g.DrawLines(&pulse, points, 6);
            text(L"Pulse", accent, x+65, y-36, 155, 67, 46, false, true);
            text(active->error.empty() ? L"Ctrl + L   Address      ·      Ctrl + T   New tab      ·      Ctrl + H   History" : active->error,
                 active->error.empty() ? muted : accent, 10, y+41, W-20, 32, 14);
            text(privateMode ? L"Private window   ·   Downloads stay on disk" : L"Ctrl + D   Bookmark      ·      Ctrl + J   Downloads      ·      Ctrl + ,   Settings",
                 privateMode ? accent : muted, 10, y+75, W-20, 25, 14);
        }
    }
    BitBlt(dest, 0, 0, width, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, previous);
    DeleteObject(buffer);
    DeleteDC(dc);
    if (!painted) { painted = true; timing("main to first paint", start); }
}

LRESULT CALLBACK Browser::dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    auto b = reinterpret_cast<Browser*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        b = static_cast<Browser*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        b->window = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(b));
    }
    if (!b) return DefWindowProcW(hwnd, msg, w, l);
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        b->window = nullptr;
        return DefWindowProcW(hwnd, msg, w, l);
    }
    return b->message(msg, w, l);
}

LRESULT Browser::message(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_CREATE: {
        dpi = GetDpiForWindow(window);
        BOOL dark = TRUE;
        DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
        edit = CreateWindowExW(0, L"EDIT", nullptr, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                               0, 0, 0, 0, window, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!edit) return -1;
        SetWindowSubclass(edit, editProc, 1, (DWORD_PTR)this);
        SendMessageW(edit, EM_SETLIMITTEXT, 65535, 0);
        setFont();
        startTabs();
        if (!privateMode) SetTimer(window, VaultTimer, 1000, nullptr);
        return 0;
    }
    case WM_COMMAND:
        if ((HWND)l == edit) {
            if (HIWORD(w) == EN_CHANGE) changed();
            if (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS) redraw();
        }
        return 0;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, RGB(247,248,252));
        SetBkColor((HDC)w, RGB(20,22,28));
        return (LRESULT)field;
    case WM_TIMER:
        if (w == VaultTimer) {
            SetTimer(window, VaultTimer, 60000, nullptr);
            checkPasswords();
        }
        if (w == WarmTimer) {
            KillTimer(window, WarmTimer);
            auto page = warm.lock();
            warm.reset();
            if (page && !page->address.empty()) prepare(page);
        }
        return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {px(480), px(300)};
        return 0;
    case WM_DPICHANGED: {
        dpi = HIWORD(w);
        setFont();
        auto rect = reinterpret_cast<RECT*>(l);
        SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left,
                     rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        return 0;
    }
    case WM_SIZE:
        if (edit && w != SIZE_MINIMIZED) layout();
        return 0;
    case WM_MOVE:
        if (active && active->controller) active->controller->NotifyParentWindowPositionChanged();
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: paint((HDC)w); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(window, &ps);
        paint(dc);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_MBUTTONDOWN: {
        int x = MulDiv(GET_X_LPARAM(l), 96, dpi);
        int y = MulDiv(GET_Y_LPARAM(l), 96, dpi);
        Strip strip(*this);
        int slot = strip.hit(x);
        if (msg == WM_LBUTTONDOWN && strip.onPlus(x, y)) {
            action(NewTab);
        } else if (y < 39 && slot >= 0 && slot < strip.slots && first + slot < count()) {
            auto tab = tabs[first+slot];
            if (msg == WM_MBUTTONDOWN || x > strip.left(slot+1)-31) close(tab);
            else {
                activate(tab);
                pressed = tab;
                dragStart = x;
                SetCapture(window);
            }
        } else if (msg == WM_LBUTTONDOWN && y >= 88 && y < barHeight) {
            int shown = min(linkSlots(strip.width - (privateMode ? 68 : 0)), (int)bookmarks.size());
            if (x >= strip.width-39) action(Menu);
            else if (x >= strip.width-119) action(Downloads);
            else if (x < 62) action(Home);
            else if (x < 98) action(Bookmark);
            else if (x < 98+shown*linkWidth) navigate(bookmarks[(x-98)/linkWidth].url);
            else if (x < 130+shown*linkWidth && shown < (int)bookmarks.size()) toolsMenu(true);
        } else if (msg == WM_LBUTTONDOWN && y >= 46 && y <= 82) {
            if (abs(x-26) <= 17) action(Back);
            else if (abs(x-64) <= 17) action(Forward);
            else if (abs(x-102) <= 17) action(active->loading ? Stop : Reload);
            else if (abs(x-(strip.width-26)) <= 17) action(NewTab);
            else if (x >= strip.width-156 && x < strip.width-50) action(ToggleAds);
            else if (abs(x-(strip.width-180)) <= 17) action(History);
            else if (abs(x-(strip.width-218)) <= 17) action(Passwords);
            else if (x >= 126 && x <= strip.width-242) selectAddress();
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!pressed && GET_Y_LPARAM(l) > px(barHeight)) return 0;
        int x = MulDiv(GET_X_LPARAM(l), 96, dpi);
        if (pressed && (w & MK_LBUTTON)) {
            if (abs(x-dragStart) > 5) dragging = true;
            if (dragging) {
                int i = index(pressed), target = std::clamp(first + Strip(*this).hit(x), 0, count()-1);
                if (i < count() && target != i) {
                    tabs.erase(tabs.begin()+i);
                    tabs.insert(tabs.begin()+target, pressed);
                    layout();
                }
            }
        }
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        RECT bar{0, 0, width, px(barHeight)};
        InvalidateRect(window, &bar, FALSE);
        return 0;
    }
    case WM_MOUSELEAVE: redraw(); return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == window) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED: pressed.reset(); dragging = false; return 0;
    case WM_MOUSEWHEEL: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(window, &p);
        if (p.y < px(39)) action(GET_WHEEL_DELTA_WPARAM(w) > 0 ? Previous : Next);
        return 0;
    }
    case WM_XBUTTONDOWN:
        action(GET_XBUTTON_WPARAM(w) == XBUTTON1 ? Back : Forward);
        return TRUE;
    case RunAction: action(static_cast<Action>(w)); return 0;
    case WM_APP + 3:
        MessageBoxW(window, w ? L"Cookies and cache cleared." : L"Could not clear cookies and cache.",
                    L"Cookies and cache – Pulse", w ? MB_ICONINFORMATION : MB_ICONERROR);
        return 0;
    case OpenPopup:
        if (!popups.empty()) {
            auto url = popups.front();
            popups.erase(popups.begin());
            add();
            navigate(url);
        }
        return 0;
    case WM_CLOSE:
        saveTabs();
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        KillTimer(window, VaultTimer);
        KillTimer(window, WarmTimer);
        pressed.reset();
        active.reset();
        tabs.clear();
        environment.Reset();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}

static void runWindow() {
    Browser app;
    wchar_t base[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, base))) {
        MessageBoxW(nullptr, L"Cannot find the local application data folder.", L"Pulse", MB_ICONERROR);
        return;
    }
    app.profile = wstring(base) + L"\\Pulse\\WebView2";
    // Keep all local data in the same profile, including isolated test runs.
    wchar_t overrideDir[32768];
    DWORD length = GetEnvironmentVariableW(L"WEBVIEW2_USER_DATA_FOLDER", overrideDir, 32768);
    if (length && length < 32768) app.profile = overrideDir;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    app.privateMode = argv && argc == 2 && !wcscmp(argv[1], L"--private");
    LocalFree(argv);
    if (!app.privateMode) SHCreateDirectoryExW(nullptr, app.profile.c_str(), nullptr);
    app.storage = pulse_state_open(utf8(app.profile + L"\\Pulse-Browser.db").c_str(), app.privateMode, &app.prefs);
    app.adSettings = app.profile + L"\\Pulse-AdBlock.ini";
    app.historyPath = utf8(app.profile + L"\\Pulse-History.tsv");
    app.vaultPath = app.profile + L"\\Pulse-Vault.db";
    WNDCLASSW wc{};
    wc.lpszClassName = L"PulseBrowser";
    wc.lpfnWndProc = Browser::dispatch;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    if (!RegisterClassW(&wc)) return;
    app.dpi = GetDpiForSystem();
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Pulse",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
        min(app.px(1160), int(work.right-work.left)), min(app.px(780), int(work.bottom-work.top)),
        nullptr, nullptr, wc.hInstance, &app);
    if (!window) return;
    ShowWindow(window, SW_SHOWDEFAULT);
    UpdateWindow(window);
    if (app.active->home && !app.active->loading) app.selectAddress();
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) &&
            (msg.hwnd == window || msg.hwnd == app.edit)) {
            Action op = shortcut((UINT)msg.wParam);
            if (msg.hwnd == app.edit && msg.wParam == VK_RETURN) op = Submit;
            if (op != None) { app.action(op); continue; }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

extern "C" void pulse_run() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return;
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok) {
        runWindow();
        Gdiplus::GdiplusShutdown(token);
    }
    CoUninitialize();
}
