#include "pulse.h"
#include "vault.h"

namespace {
enum { Master = 201, Repeat, Logins, Site, User, Password, NewLogin, Reveal, RemoveLogin, Display, Status };

// Keep secret input out of std::string, logs, WebView2 and the clipboard.
struct Input {
    char bytes[PULSE_SECRET]{};
    bool read(HWND field) {
        if (GetWindowTextLengthW(field) >= PULSE_SECRET) return false;
        wchar_t value[PULSE_SECRET]{};
        int length = GetWindowTextW(field, value, PULSE_SECRET);
        bool ok = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, length+1,
                                      bytes, PULSE_SECRET, nullptr, nullptr) > 0;
        SecureZeroMemory(value, sizeof value);
        return ok;
    }
    ~Input() { SecureZeroMemory(bytes, sizeof bytes); }
};

struct VaultDialog {
    Browser& app;
    PulseVault* vault;
    HWND dialog{}, status{}, master{}, repeat{}, list{}, site{}, user{}, password{}, display{};
    int current = -1;
    ULONGLONG lockAt = 0, hideAt = 0;
    VaultDialog(Browser& browser, PulseVault* v) : app(browser), vault(v) {}
    HWND add(LPCWSTR type, LPCWSTR caption, int id, int x, int y, int w, int h, DWORD style = 0) {
        HWND child = CreateWindowExW(0, type, caption, WS_CHILD | WS_VISIBLE | style,
            app.px(x), app.px(y), app.px(w), app.px(h), dialog,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(child, WM_SETFONT, (WPARAM)app.font, FALSE);
        return child;
    }
    HWND input(LPCWSTR label, int id, int y, bool secret = false) {
        add(L"STATIC", label, -1, 16, y, 150, 26, SS_CENTERIMAGE);
        auto edit = add(L"EDIT", L"", id, 174, y, 390, 26, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL |
                        (secret ? ES_PASSWORD : 0));
        // Accept an extra character so an overlong paste is rejected, never truncated and saved.
        SendMessageW(edit, EM_SETLIMITTEXT, secret ? PULSE_SECRET : PULSE_FIELD, 0);
        return edit;
    }
    void size(int height) {
        RECT parent{}, r{0, 0, app.px(580), app.px(height)};
        GetWindowRect(app.window, &parent);
        AdjustWindowRectExForDpi(&r, (DWORD)GetWindowLongPtrW(dialog, GWL_STYLE), FALSE,
                                 (DWORD)GetWindowLongPtrW(dialog, GWL_EXSTYLE), app.dpi);
        int w = r.right-r.left, h = r.bottom-r.top;
        SetWindowPos(dialog, nullptr, std::max(0L, (parent.left+parent.right-w)/2),
                     std::max(0L, (parent.top+parent.bottom-h)/2), w, h, SWP_NOZORDER);
    }
    void message(const wchar_t* text) { SetWindowTextW(status, text); }
    void report(int result) {
        switch (result) {
        case VAULT_SAME: message(L"Change the password on the site first. This password is unchanged."); break;
        case VAULT_DUPLICATE: message(L"That account exists. Select it in the list to replace its password."); break;
        case VAULT_INVALID: message(L"Check all fields. A value is empty or too long."); break;
        case VAULT_MASTER: message(L"Use at least 15 characters for your master password."); break;
        case VAULT_MISMATCH: message(L"The two master passwords do not match."); break;
        case VAULT_DENIED: message(L"Wrong master password or damaged vault."); break;
        default: message(L"Vault unavailable or changed. Lock and reopen it."); break;
        }
    }
    void hide() {
        hideAt = 0;
        if (display) SetWindowTextW(display, L"");
        pulse_vault_hide(vault);
    }
    void select(int i) {
        hide();
        current = i;
        SetWindowTextW(site, wide(pulse_vault_site(vault, i)).c_str());
        SetWindowTextW(user, wide(pulse_vault_user(vault, i)).c_str());
        SetWindowTextW(password, L"");
        EnableWindow(GetDlgItem(dialog, RemoveLogin), i >= 0);
        EnableWindow(GetDlgItem(dialog, Reveal), pulse_vault_days(vault, i) > 0);
        SetDlgItemTextW(dialog, IDOK, i < 0 ? L"Save" : L"Replace");
        message(i < 0 ? L"New account. Passwords are removed after 90 days." :
            pulse_vault_days(vault, i) ? L"Change your password on the website before replacing it here." :
            L"Password unavailable. Change or reset it on the website, then replace it here.");
    }
    bool refresh() {
        int count = pulse_vault_refresh(vault);
        if (count < 0) {
            MessageBoxW(dialog, L"Cannot verify vault entries.", L"Pulse", MB_ICONERROR);
            EndDialog(dialog, IDCANCEL);
            return false;
        }
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        for (int i = 0; i < count; ++i) {
            int days = pulse_vault_days(vault, i);
            wstring line = days ? std::to_wstring(days) + L" days" : L"Change now";
            line += L"    " + wide(pulse_vault_site(vault, i)) + L"    ·    " + wide(pulse_vault_user(vault, i));
            SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)line.c_str());
        }
        select(-1);
        return true;
    }
    void init() {
        bool create = pulse_vault_new(vault) != 0;
        BOOL dark = TRUE;
        DwmSetWindowAttribute(dialog, 20, &dark, sizeof dark);
        SetWindowTextW(dialog, L"Passwords – Pulse");
        size(228);
        add(L"STATIC", create ? L"Create a local vault. Choose a unique master password of at least 15 characters. There is no recovery if you forget it." :
            L"Unlock your local password vault. It locks when you close this window or after two minutes.", -1, 16, 14, 548, 45);
        master = input(L"Master password", Master, 64, true);
        if (create) repeat = input(L"Confirm password", Repeat, 99, true);
        status = add(L"STATIC", L"", Status, 16, 134, 548, 38);
        add(L"BUTTON", create ? L"Create vault" : L"Unlock", IDOK, 320, 176, 120, 35, WS_TABSTOP | BS_DEFPUSHBUTTON);
        add(L"BUTTON", L"Cancel", IDCANCEL, 452, 176, 112, 35, WS_TABSTOP);
        SetFocus(master);
    }
    void unlock() {
        Input a, b;
        bool ok = a.read(master) && (!repeat || b.read(repeat));
        SetWindowTextW(master, L"");
        if (repeat) SetWindowTextW(repeat, L"");
        int result = ok ? pulse_vault_unlock(vault, a.bytes, b.bytes) : VAULT_INVALID;
        if (result != VAULT_OK) { report(result); SetFocus(master); return; }
        while (HWND child = GetWindow(dialog, GW_CHILD)) DestroyWindow(child);
        master = repeat = nullptr;
        size(508);
        add(L"STATIC", L"Saved accounts     ·     Time remaining until removal", -1, 16, 14, 544, 25);
        list = add(L"LISTBOX", L"", Logins, 16, 40, 548, 130, LBS_NOTIFY | WS_BORDER | WS_VSCROLL |
                   LBS_NOINTEGRALHEIGHT | WS_TABSTOP);
        add(L"BUTTON", L"New account", NewLogin, 16, 180, 125, 32, WS_TABSTOP);
        add(L"BUTTON", L"Show for 15 s", Reveal, 150, 180, 130, 32, WS_TABSTOP);
        add(L"BUTTON", L"Delete…", RemoveLogin, 460, 180, 104, 32, WS_TABSTOP);
        display = add(L"EDIT", L"", Display, 16, 220, 548, 26, ES_READONLY | ES_AUTOHSCROLL | WS_TABSTOP);
        site = input(L"Website", Site, 254);
        user = input(L"Username", User, 290);
        password = input(L"New password", Password, 326, true);
        status = add(L"STATIC", L"", Status, 16, 366, 548, 48);
        add(L"STATIC", L"Locks automatically after 2 minutes.", -1, 16, 456, 286, 34, SS_CENTERIMAGE);
        add(L"BUTTON", L"Save", IDOK, 320, 456, 120, 34, WS_TABSTOP | BS_DEFPUSHBUTTON);
        add(L"BUTTON", L"Lock", IDCANCEL, 452, 456, 112, 34, WS_TABSTOP);
        lockAt = GetTickCount64() + 120000;
        SetTimer(dialog, 1, 500, nullptr);
        if (refresh()) SetFocus(site);
    }
    void save() {
        hide();
        Input a, b, p;
        int result = a.read(site) && b.read(user) && p.read(password) ?
            pulse_vault_save(vault, current, a.bytes, b.bytes, p.bytes) : VAULT_INVALID;
        SetWindowTextW(password, L"");
        if (result != VAULT_OK) report(result);
        else if (refresh()) message(L"Saved locally. Change the password on the site before 90 days.");
    }
    void reveal() {
        hide();
        const char* text = pulse_vault_reveal(vault, current);
        if (!text) { message(L"Password unavailable. Check the expiration date."); return; }
        wchar_t value[PULSE_SECRET]{};
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, value, PULSE_SECRET);
        SetWindowTextW(display, value);
        SecureZeroMemory(value, sizeof value);
        pulse_vault_hide(vault);
        hideAt = GetTickCount64() + 15000;
    }
    static INT_PTR CALLBACK procedure(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_INITDIALOG) {
            SetWindowLongPtrW(dlg, DWLP_USER, l);
            auto self = reinterpret_cast<VaultDialog*>(l);
            self->dialog = dlg;
            self->init();
            return FALSE;
        }
        auto self = reinterpret_cast<VaultDialog*>(GetWindowLongPtrW(dlg, DWLP_USER));
        if (!self) return FALSE;
        if (msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) self->hide();
        if (msg == WM_TIMER || msg == WM_COMMAND) {
            if (self->lockAt && GetTickCount64() >= self->lockAt) {
                EndDialog(dlg, IDCANCEL);
                return TRUE;
            }
            if (self->hideAt && (GetTickCount64() >= self->hideAt ||
                                 !pulse_vault_days(self->vault, self->current))) self->hide();
        }
        if (msg != WM_COMMAND) return FALSE;
        if (LOWORD(w) == IDCANCEL) { EndDialog(dlg, IDCANCEL); return TRUE; }
        if (LOWORD(w) == IDOK) {
            if (self->master) self->unlock(); else self->save();
            return TRUE;
        }
        if (!self->list) return FALSE;
        switch (LOWORD(w)) {
        case Logins:
            if (HIWORD(w) == LBN_SELCHANGE) self->select((int)SendMessageW(self->list, LB_GETCURSEL, 0, 0));
            return TRUE;
        case NewLogin:
            SendMessageW(self->list, LB_SETCURSEL, (WPARAM)-1, 0);
            self->select(-1);
            SetFocus(self->site);
            return TRUE;
        case Reveal: self->reveal(); return TRUE;
        case RemoveLogin:
            self->hide();
            if (MessageBoxW(dlg, L"Delete this account and its password from Pulse?", L"Delete account",
                            MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES && GetTickCount64() < self->lockAt) {
                if (pulse_vault_remove(self->vault, self->current) != VAULT_OK) self->report(VAULT_ERROR);
                else self->refresh();
            }
            return TRUE;
        }
        return FALSE;
    }
};
}

void Browser::showPasswords() {
    if (vaultBusy) return;
    vaultBusy = true;
    SHCreateDirectoryExW(window, profile.c_str(), nullptr);
    PulseVault* vault = pulse_vault_open(utf8(vaultPath).c_str());
    if (vault) {
        struct alignas(DWORD) { DLGTEMPLATE header; WORD menu, cls, title; } dlg{};
        dlg.header.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
        VaultDialog state(*this, vault);
        DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &dlg.header, window,
                                VaultDialog::procedure, reinterpret_cast<LPARAM>(&state));
        pulse_vault_close(vault);
    } else MessageBoxW(window, L"Cannot open the local vault.", L"Pulse", MB_ICONERROR);
    vaultBusy = false;
    checkPasswords();
}

void Browser::checkPasswords() {
    int state = GetFileAttributesW(vaultPath.c_str()) == INVALID_FILE_ATTRIBUTES ? 0 :
        pulse_vault_pending(utf8(vaultPath).c_str());
    if (state != vaultState) { vaultState = state; nextReminder = {}; redraw(); }
    if (!state || vaultBusy || !IsWindowEnabled(window) || Clock::now() < nextReminder) return;
    nextReminder = Clock::now() + std::chrono::hours(24);
    vaultBusy = true;
    MessageBoxW(window, state < 0 ? L"Pulse could not check password expiration. Check the vault." :
        state == 2 ? L"Expired passwords were removed. Reset them on the websites and update Passwords (Ctrl+Shift+P)." :
        L"Passwords expire within 7 days. Change them on the websites and update Passwords (Ctrl+Shift+P).",
        L"Pulse passwords", MB_OK | MB_ICONWARNING);
    vaultBusy = false;
}
