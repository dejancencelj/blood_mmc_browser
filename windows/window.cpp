#include "pulse.h"
#include <windowsx.h>
#include <shellapi.h>
#include <objidl.h>
#include <shlwapi.h>
#include "games.h"
using std::min;
using std::max;
#pragma warning(push)
#pragma warning(disable: 4458) // Windows SDK 10.0.19041 GDI+ headers
#include <gdiplus.h>
#pragma warning(pop)

// GDI+ reads the stream lazily. Share each decoded cover across all new tabs.
struct GameArt {
    struct Cover {
        ComPtr<IStream> stream;
        std::unique_ptr<Gdiplus::Image> image;
    } covers[pulse_game_count];
    Gdiplus::Image* get(int i) {
        auto& cover = covers[i];
        if (!cover.image) {
            const auto& game = pulse_games[i];
            cover.stream.Attach(SHCreateMemStream(game.cover, static_cast<UINT>(game.bytes)));
            if (cover.stream) cover.image.reset(Gdiplus::Image::FromStream(cover.stream.Get()));
        }
        return cover.image.get();
    }
};

namespace {
constexpr int barHeight = Browser::tabsHeight + Browser::toolbarHeight, linkWidth = 136;
int linkSlots(int width) { return std::max(0, (width - 169) / linkWidth); }
struct Toolbar {
    bool compact;
    int adLeft, history, passwords, downloads, network, addressRight;
    explicit Toolbar(int width) : compact(width < 640), adLeft(width - (compact ? 84 : 156)),
        history(adLeft - 24), passwords(history - 38), downloads(passwords - 38),
        network(downloads - 38), addressRight(network - 24) {}
};
struct Strip {
    static constexpr int plusWidth = 36, rowHeight = 40;
    int width, height, side, slots, size, visible;
    explicit Strip(const Browser& b) {
        width = MulDiv(b.width, 96, b.dpi);
        height = MulDiv(b.height, 96, b.dpi);
        side = b.prefs.tabs_left ? std::clamp(width / 5, 152, 232) : 0;
        const int space = max(1, (side ? height - Browser::toolbarHeight : width) - 16 - plusWidth);
        slots = max(1, space / (side ? rowHeight : 116));
        visible = min(slots, b.count());
        size = side ? rowHeight : min(220, space / max(1, visible));
    }
    int lift() const { return side ? Browser::tabsHeight : 0; }
    int left(int slot) const { return side ? 8 : 8 + slot * size; }
    int top(int slot) const { return side ? Browser::toolbarHeight + 8 + slot * size : 5; }
    int tabWidth() const { return side ? side - 16 : size - 2; }
    int axis(int x, int y) const { return side ? y - Browser::toolbarHeight : x; }
    int hit(int x, int y) const {
        int pos = axis(x, y);
        return pos < 8 ? -1 : (pos - 8) / size;
    }
    bool contains(int x, int y) const {
        return side ? x >= 0 && x < side && y >= Browser::toolbarHeight : y >= 0 && y < Browser::tabsHeight;
    }
    bool onPlus(int x, int y) const {
        return x >= left(visible) && x < left(visible) + (side ? tabWidth() : plusWidth)
            && y >= top(visible) && y < top(visible) + 34;
    }
};

// Logical client coordinates are shared by drawing, hit-testing and keyboard navigation.
struct GameGrid {
    static constexpr int gap = 18;
    int left, top, columns, cardWidth, cardHeight, artHeight, first, end, rows, lastRow;
    bool logo, hints, compact;
    GameGrid(const Browser& b, const Strip& strip) {
        const int area = strip.width - strip.side, height = strip.height - b.contentTop();
        columns = std::clamp((area - 22) / 300, 1, min(3, int(pulse_game_count)));
        cardWidth = std::clamp((area - 40 - gap*(columns-1)) / columns, 160, 352);
        logo = height >= 372;
        hints = height >= 480;
        int header = logo ? 124 : 32, footer = hints ? 68 : 0;
        artHeight = std::clamp(height - header - footer - 88, 0, cardWidth*9/16);
        compact = artHeight < 100;
        cardHeight = compact ? 76 : artHeight + 64;
        int total = (pulse_game_count + columns - 1) / columns;
        rows = std::clamp((height - header - footer - 6) / (cardHeight+gap), 1, total);
        lastRow = total - rows;
        first = std::clamp(b.gameRow, 0, lastRow) * columns;
        end = min(int(pulse_game_count), first + rows*columns);
        left = strip.side + (area - columns*(cardWidth+gap) + gap)/2;
        top = b.contentTop() + header + max(0, (height - header - footer - rows*(cardHeight+gap) + gap)/2);
    }
    int x(int i) const { return left + (i-first)%columns * (cardWidth+gap); }
    int y(int i) const { return top + (i-first)/columns * (cardHeight+gap); }
    int hit(int mx, int my) const {
        for (int i = first; i < end; ++i)
            if (mx >= x(i) && mx < x(i)+cardWidth && my >= y(i) && my < y(i)+cardHeight) return i;
        return -1;
    }
};

bool down(UINT key) { return (GetKeyState(key) & 0x8000) != 0; }

LRESULT CALLBACK editProc(HWND edit, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto b = reinterpret_cast<Browser*>(data);
    if (msg == WM_KEYDOWN && w == VK_TAB && !down(VK_CONTROL) && b->active && b->active->home) {
        b->focusedGame = GameGrid(*b, Strip(*b)).first;
        SetFocus(b->window);
        b->redraw();
        return 0;
    }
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
        case 'E': return down(VK_SHIFT) ? Network : None;
        case 'J': return Downloads;
        case 'F': return FindPage;
        case 'N': return down(VK_SHIFT) ? PrivateWindow : None;
        case VK_DELETE: return down(VK_SHIFT) ? ClearData : None;
        case VK_F5: return HardReload;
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
    const Strip strip(*this);
    const Toolbar bar(strip.width);
    int top = px(contentTop());
    MoveWindow(edit, px(143), px(53 - strip.lift()), max(1, px(bar.addressRight - 158)), px(22), TRUE);
    const bool createTips = !toolbarTips;
    if (createTips) {
        INITCOMMONCONTROLSEX init{sizeof(init), ICC_WIN95_CLASSES};
        InitCommonControlsEx(&init);
        toolbarTips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
            WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            CW_USEDEFAULT, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    auto tip = [&](Action id, int x, const wchar_t* label, int radius = 17) {
        TOOLINFOW info{};
        info.cbSize = sizeof(info);
        info.uFlags = TTF_SUBCLASS;
        info.hwnd = window;
        info.uId = id;
        info.rect = {px(x - radius), px(47 - strip.lift()), px(x + radius), px(81 - strip.lift())};
        info.lpszText = const_cast<LPWSTR>(label);
        SendMessageW(toolbarTips, createTips ? TTM_ADDTOOLW : TTM_NEWTOOLRECTW, 0, (LPARAM)&info);
    };
    tip(Network, bar.network, L"Network (Ctrl+Shift+E)");
    tip(Downloads, bar.downloads, L"Downloads (Ctrl+J)");
    tip(Passwords, bar.passwords, L"Passwords (Ctrl+Shift+P)");
    tip(History, bar.history, L"History (Ctrl+H)");
    tip(ToggleAds, (bar.adLeft + strip.width - 50) / 2, L"AdBlock (Ctrl+Shift+A)", bar.compact ? 17 : 53);
    tip(NewTab, strip.width - 26, L"New tab (Ctrl+T)");
    RECT bounds{px(strip.side), top, width, max(top, height)};
    for (auto& page : tabs)
        if (page->controller) page->controller->put_Bounds(bounds);
    int slots = strip.slots;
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
    hotGame = focusedGame = -1;
    gameRow = 0;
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

void Tab::setFavicon(IStream* png) {
    if (favicon) DestroyIcon(favicon);
    favicon = nullptr;
    if (!png) return;
    STATSTG info{};
    if (FAILED(png->Stat(&info, STATFLAG_NONAME)) || !info.cbSize.QuadPart ||
        info.cbSize.QuadPart > 1024 * 1024 || FAILED(png->Seek({}, STREAM_SEEK_SET, nullptr))) return;
    // GetHICON copies the pixels before WebView2 releases the stream.
    Gdiplus::Bitmap image(png);
    if (image.GetLastStatus() == Gdiplus::Ok && image.GetWidth() <= 512 && image.GetHeight() <= 512)
        image.GetHICON(&favicon);
}

void Browser::paint(HDC dest) {
    using namespace Gdiplus;
    if (!active || width <= 0 || height <= 0) return;
    const Strip strip(*this);
    RECT clip{};
    GetClipBox(dest, &clip);
    // Hovering over a tab needs only a strip-sized buffer, even on a large display.
    const int bufferWidth = min(width, (int)clip.right);
    const int h = min(active->home || strip.side ? height : px(contentTop()), (int)clip.bottom);
    if (bufferWidth <= 0 || h <= 0) return;
    HDC dc = CreateCompatibleDC(dest);
    HBITMAP buffer = CreateCompatibleBitmap(dest, bufferWidth, h);
    auto previous = SelectObject(dc, buffer);
    {
        Graphics g(dc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        float scale = dpi / 96.f;
        g.ScaleTransform(scale, scale);
        const int W = strip.width;
        const Toolbar tools(W);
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
        if (strip.side) {
            fill(Color(16,17,23), 0, toolbarHeight, strip.side, strip.height-toolbarHeight+1);
            fill(Color(48,51,61), strip.side-1, toolbarHeight, 1, strip.height-toolbarHeight+1);
        } else fill(Color(16,17,23), 0, 0, W+1, tabsHeight);
        POINT mouse{};
        GetCursorPos(&mouse);
        ScreenToClient(window, &mouse);
        int mx = MulDiv(mouse.x, 96, dpi), my = MulDiv(mouse.y, 96, dpi);
        for (int slot = 0; slot < strip.visible; ++slot) {
            int x = strip.left(slot), y = strip.top(slot), tw = strip.tabWidth();
            auto& tab = tabs[first+slot];
            bool current = active == tab;
            bool hover = mx >= x && mx < x+tw && my >= y && my < y+34;
            if (current || hover) {
                fill(current ? bar : Color(29,31,40), x, y, tw, strip.side ? 36 : 40, 9);
                if (current && strip.side) fill(accent, x, y+7, 3, 22, 1);
                else if (current) fill(accent, x+8, y, tw-16, 2, 1);
                if (hover && mx > x+tw-29)
                    fill(Color(66,71,84), x+tw-28, y+7, 22, 22, 6);
            }
            if (!tab->favicon && (!tab->home || tab->deferred || tab->loading)) {
                Pen globe(muted, 1.3f);
                g.DrawEllipse(&globe, x+11, y+11, 14, 14);
                g.DrawEllipse(&globe, x+15, y+11, 6, 14);
                g.DrawLine(&globe, x+11, y+18, x+25, y+18);
            }
            text(tab->error.empty() ? tab->title : tab->error, current ? ink : muted,
                 x+34, y, tw-65, 34, 13, false);
            Pen closePen(current ? ink : muted, 1.4f);
            g.DrawLine(&closePen, x+tw-21, y+14, x+tw-13, y+22);
            g.DrawLine(&closePen, x+tw-21, y+22, x+tw-13, y+14);
        }
        const int plusX = strip.left(strip.visible) + 18, plusY = strip.top(strip.visible) + 17;
        if (strip.onPlus(mx, my))
            fill(Color(66,71,84), plusX-15, plusY-15, strip.side ? strip.tabWidth()-6 : 30, 30, 8);
        Pen tabPlus(ink, 1.8f);
        g.DrawLine(&tabPlus, plusX-7, plusY, plusX+7, plusY);
        g.DrawLine(&tabPlus, plusX, plusY-7, plusX, plusY+7);
        if (strip.side) {
            text(L"New tab", ink, plusX+16, plusY-17, 78, 34, 13, false);
            if (strip.side >= 180) text(L"Ctrl+T", muted, strip.side-70, plusY-17, 52, 34, 12);
        }
        // Keep toolbar coordinates identical in both layouts.
        g.TranslateTransform(0.f, -(REAL)strip.lift());
        my += strip.lift();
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
        if (privateMode) text(L"Private", accent, W-106, 90, 66, 28, 13, true, true);
        item(L"···", W-39, 36, ink, 21);
        for (int x : {26, 64, 102, tools.network, tools.downloads, tools.passwords, tools.history, W-26})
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
        Pen activity(network ? accent : ink, 1.8f);
        activity.SetLineJoin(LineJoinRound);
        const int nx = tools.network, dx = tools.downloads;
        Point wave[] = {{nx-10,65},{nx-6,65},{nx-3,55},{nx+2,73},{nx+5,63},{nx+10,63}};
        g.DrawLines(&activity, wave, 6);
        Pen download(ink, 1.8f);
        download.SetLineJoin(LineJoinRound);
        Point head[] = {{dx-5,62},{dx,67},{dx+5,62}};
        Point tray[] = {{dx-9,67},{dx-9,72},{dx+9,72},{dx+9,67}};
        g.DrawLine(&download, dx, 55, dx, 67);
        g.DrawLines(&download, head, 3);
        g.DrawLines(&download, tray, 4);
        const int hx = tools.history, kx = tools.passwords;
        Pen clockPen(ink, 1.7f);
        g.DrawEllipse(&clockPen, hx-9, 55, 18, 18);
        g.DrawLine(&clockPen, hx, 58, hx, 64);
        g.DrawLine(&clockPen, hx, 64, hx+5, 67);
        Pen keyPen(vaultState ? accent : ink, 1.8f);
        g.DrawEllipse(&keyPen, kx-10, 59, 10, 10);
        g.DrawLine(&keyPen, kx, 64, kx+10, 64);
        g.DrawLine(&keyPen, kx+9, 64, kx+9, 69);
        g.DrawLine(&keyPen, kx+5, 64, kx+5, 67);
        if (vaultState) text(L"!", accent, kx+4, 45, 12, 16, 13, true, true);
        fill(GetFocus() == edit || !active->error.empty() ? accent : Color(57,62,75),
             126, 46, tools.addressRight-126, 36, 18);
        fill(Color(20,22,28), 127, 47, tools.addressRight-128, 34, 17);
        if (active->loading) fill(accent, 143, 80, (tools.addressRight-160)/3, 2, 1);
        const int ax = tools.adLeft;
        const bool available = !active->home && active->filterReady && !active->site.empty();
        const bool enabled = available && active->blockAds;
        const bool hover = available && mx >= ax && mx < W-50 && my >= 46 && my <= 82;
        fill(hover ? Color(67,71,84) : enabled ? Color(65,40,52) : Color(29,31,40),
             ax, 47, W-50-ax, 34, 10);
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
        if (!tools.compact) text(label, state, ax+28, 47, 77, 34, 12, false, true);
        if (active->home && h > px(contentTop()) && bufferWidth > px(strip.side)) {
            g.TranslateTransform(0.f, (REAL)strip.lift());
            const GameGrid grid(*this, strip);
            const int center = (W+strip.side)/2, area = W-strip.side;
            if (grid.logo) {
                int x = center-85, y = grid.top-98;
                Pen pulse(accent, 4.f);
                pulse.SetLineJoin(LineJoinRound);
                pulse.SetStartCap(LineCapRound);
                pulse.SetEndCap(LineCapRound);
                Point points[] = {{x,y+3},{x+12,y+3},{x+20,y-16},{x+32,y+18},{x+40,y+3},{x+50,y+3}};
                g.DrawLines(&pulse, points, 6);
                text(L"Pulse", accent, x+58, y-29, 130, 54, 42, false, true);
                text(wide(PULSE_VERSION_LABEL), muted, center-120, y+25, 240, 21, 13);
            }
            text(L"Games", ink, grid.left, grid.top-32, 88, 24, 15, false, true);
            if (!active->error.empty() || privateMode)
                text(active->error.empty() ? L"Private window" : active->error, accent,
                     grid.left+80, grid.top-32, grid.cardWidth-80, 24, 13, false);
            if (!gameArt) gameArt = std::make_shared<GameArt>();
            for (int i = grid.first; i < grid.end; ++i) {
                const int x = grid.x(i), y = grid.y(i), cw = grid.cardWidth;
                const int aw = grid.compact ? std::clamp(cw-234, 58, 112) : cw;
                const int ah = grid.compact ? grid.cardHeight : grid.artHeight;
                const bool highlighted = hotGame == i || (GetFocus() == window && focusedGame == i);
                if (highlighted) fill(accent, x-2, y-2, cw+4, grid.cardHeight+4, 16);
                fill(highlighted ? Color(48,52,66) : bar, x, y, cw, grid.cardHeight, 14);
                auto image = gameArt->get(i);
                if (image && ah > 0) {
                    GraphicsPath clipPath;
                    clipPath.AddArc(x,y,28,28,180,90);
                    if (grid.compact) {
                        clipPath.AddLine(x+aw, y, x+aw, y+ah);
                        clipPath.AddArc(x, y+ah-28, 28, 28, 90, 90);
                    } else {
                        clipPath.AddArc(x+aw-28,y,28,28,270,90);
                        clipPath.AddLine(x+aw,y+ah,x,y+ah);
                    }
                    clipPath.CloseFigure();
                    auto savedClip = g.Save();
                    g.SetClip(&clipPath);
                    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                    int iw = max(aw, (ah*16+8)/9), ih = max(ah, iw*9/16);
                    g.DrawImage(image, x+(aw-iw)/2, y+(ah-ih)/2, iw, ih);
                    g.Restore(savedClip);
                }
                const auto& game = pulse_games[i];
                wstring url = wide(game.url);
                const auto host = url.find(L"://")+3;
                const int offset = grid.compact ? aw : 0;
                const int details = y + (grid.compact ? (grid.cardHeight-64)/2 : ah);
                text(wide(game.title), ink, x+offset+13, details+8, cw-offset-70, 25, 16, false, true);
                text(url.substr(host, url.find(L'/',host)-host), muted, x+offset+14, details+31, cw-offset-70, 23, 13, false);
                const int cx = x+cw-33, cy = details+32;
                SolidBrush disc(accent), icon(Color(21,23,30));
                g.FillEllipse(&disc,cx-17,cy-17,34,34);
                Point play[] = {{cx-4,cy-7},{cx+7,cy},{cx-4,cy+7}};
                g.FillPolygon(&icon,play,3);
            }
            if (grid.hints) {
                int y = grid.top + grid.rows*(grid.cardHeight+GameGrid::gap);
                text(area > 440 ? L"Ctrl + L   Address      ·      Ctrl + T   New tab      ·      Ctrl + H   History" : L"Ctrl + L   Address      ·      Ctrl + T   New tab",
                     muted, strip.side+10, y, area-20, 26, 13);
                if (area > 520) text(privateMode ? L"Private window   ·   Downloads stay on disk" : L"Ctrl + D   Bookmark      ·      Ctrl + J   Downloads      ·      Ctrl + ,   Settings",
                     privateMode ? accent : muted, strip.side+10, y+25, area-20, 24, 13);
            }
        }
    }
    // Draw the native icons in device pixels after GDI+ releases the buffer.
    auto appIcon = reinterpret_cast<HICON>(GetClassLongPtrW(window, GCLP_HICONSM));
    for (int slot = 0; slot < strip.visible; ++slot) {
        const auto& tab = tabs[first+slot];
        HICON icon = tab->favicon;
        if (!icon && tab->home && !tab->deferred && !tab->loading) icon = appIcon;
        if (icon) DrawIconEx(dc, px(strip.left(slot)+10), px(strip.top(slot)+10),
                             icon, px(16), px(16), 0, nullptr, DI_NORMAL);
    }
    BitBlt(dest, 0, 0, bufferWidth, h, dc, 0, 0, SRCCOPY);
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
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && active && active->home && hotGame >= 0) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
        if (active && active->home && focusedGame >= 0) {
            const GameGrid grid(*this, Strip(*this));
            int next = focusedGame;
            if (w == VK_RETURN || w == VK_SPACE) {
                navigate(wide(pulse_games[focusedGame].url));
                return 0;
            }
            if (w == VK_TAB) next += down(VK_SHIFT) ? -1 : 1;
            else if (w == VK_RIGHT || w == VK_LEFT) next += w == VK_RIGHT ? 1 : -1;
            else if (w == VK_UP || w == VK_DOWN) next += w == VK_DOWN ? grid.columns : -grid.columns;
            else break;
            if (next < 0 || next >= pulse_game_count) {
                focusedGame = -1;
                selectAddress();
            } else {
                focusedGame = next;
                if (next < grid.first || next >= grid.end) gameRow = min(grid.lastRow, next/grid.columns);
            }
            redraw();
            return 0;
        }
        break;
    case WM_LBUTTONDOWN: case WM_MBUTTONDOWN: {
        int x = MulDiv(GET_X_LPARAM(l), 96, dpi);
        int y = MulDiv(GET_Y_LPARAM(l), 96, dpi);
        Strip strip(*this);
        if (active && active->home && !active->loading && y >= contentTop() && x >= strip.side) {
            const int game = GameGrid(*this, strip).hit(x, y);
            if (game >= 0) {
                if (msg == WM_MBUTTONDOWN || down(VK_CONTROL)) add();
                navigate(wide(pulse_games[game].url));
            }
            return 0;
        }
        int slot = strip.hit(x, y);
        if (msg == WM_LBUTTONDOWN && strip.onPlus(x, y)) {
            action(NewTab);
            return 0;
        }
        if (strip.contains(x, y) && slot >= 0 && slot < strip.visible &&
                x >= strip.left(slot) && x < strip.left(slot) + strip.tabWidth()) {
            auto tab = tabs[first+slot];
            if (msg == WM_MBUTTONDOWN || x > strip.left(slot)+strip.tabWidth()-29) close(tab);
            else {
                activate(tab);
                pressed = tab;
                dragStart = strip.axis(x, y);
                SetCapture(window);
            }
            return 0;
        }
        y += strip.lift();
        if (msg == WM_LBUTTONDOWN && y >= 88 && y < barHeight) {
            int shown = min(linkSlots(strip.width - (privateMode ? 68 : 0)), (int)bookmarks.size());
            if (x >= strip.width-39) action(Menu);
            else if (x < 62) action(Home);
            else if (x < 98) action(Bookmark);
            else if (x < 98+shown*linkWidth) navigate(bookmarks[(x-98)/linkWidth].url);
            else if (x < 130+shown*linkWidth && shown < (int)bookmarks.size()) toolsMenu(true);
        } else if (msg == WM_LBUTTONDOWN && y >= 46 && y <= 82) {
            const Toolbar tools(strip.width);
            if (abs(x-26) <= 17) action(Back);
            else if (abs(x-64) <= 17) action(Forward);
            else if (abs(x-102) <= 17) action(active->loading ? Stop : Reload);
            else if (abs(x-(strip.width-26)) <= 17) action(NewTab);
            else if (x >= tools.adLeft && x < strip.width-50) action(ToggleAds);
            else if (abs(x-tools.history) <= 17) action(History);
            else if (abs(x-tools.passwords) <= 17) action(Passwords);
            else if (abs(x-tools.downloads) <= 17) action(Downloads);
            else if (abs(x-tools.network) <= 17) action(Network);
            else if (x >= 126 && x <= tools.addressRight) selectAddress();
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        Strip strip(*this);
        int x = MulDiv(GET_X_LPARAM(l), 96, dpi);
        int y = MulDiv(GET_Y_LPARAM(l), 96, dpi);
        const bool sidebar = strip.side && strip.contains(x, y);
        const int game = active && active->home && !active->loading && !pressed ? GameGrid(*this, strip).hit(x,y) : -1;
        if (game != hotGame) {
            hotGame = game;
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            SetCursor(LoadCursorW(nullptr, game >= 0 ? IDC_HAND : IDC_ARROW));
            redraw();
        }
        if (!pressed && !overSidebar && y >= contentTop() && !sidebar) return 0;
        if (pressed && (w & MK_LBUTTON)) {
            if (abs(strip.axis(x,y)-dragStart) > 5) dragging = true;
            if (dragging) {
                int i = index(pressed), target = std::clamp(first + strip.hit(x,y), 0, count()-1);
                if (i < count() && target != i) {
                    tabs.erase(tabs.begin()+i);
                    tabs.insert(tabs.begin()+target, pressed);
                    layout();
                }
            }
        }
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        RECT bar{0, 0, width, px(contentTop())};
        if (!sidebar || !overSidebar) InvalidateRect(window, &bar, FALSE);
        if (sidebar || overSidebar) {
            RECT area{0, bar.bottom, px(strip.side), height};
            InvalidateRect(window, &area, FALSE);
        }
        overSidebar = sidebar;
        return 0;
    }
    case WM_MOUSELEAVE: overSidebar = false; hotGame = -1; redraw(); return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == window) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED: pressed.reset(); dragging = false; return 0;
    case WM_MOUSEWHEEL: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(window, &p);
        const Strip strip(*this);
        if (strip.contains(MulDiv(p.x, 96, dpi), MulDiv(p.y, 96, dpi)))
            action(GET_WHEEL_DELTA_WPARAM(w) > 0 ? Previous : Next);
        else if (active && active->home && p.y >= px(contentTop())) {
            const GameGrid grid(*this, strip);
            gameRow = std::clamp(grid.first/grid.columns + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? -1 : 1), 0, grid.lastRow);
            hotGame = focusedGame = -1;
            redraw();
        }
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
    case CacheClearFailed:
        MessageBoxW(window, L"Could not clear the browser cache.", L"Pulse", MB_ICONWARNING);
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
        if (network) DestroyWindow(network);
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
    app.dpi = GetDpiForSystem();
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpszClassName = L"PulseBrowser";
    wc.lpfnWndProc = Browser::dispatch;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    // Blood embeds the package icon as resource group 1.
    auto loadIcon = [&](int metric) {
        int size = GetSystemMetricsForDpi(metric, app.dpi);
        return static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1),
                                            IMAGE_ICON, size, size, LR_SHARED));
    };
    wc.hIcon = loadIcon(SM_CXICON);
    wc.hIconSm = loadIcon(SM_CXSMICON);
    if (!RegisterClassExW(&wc)) return;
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
        if (app.network && IsDialogMessageW(app.network, &msg)) continue;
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
