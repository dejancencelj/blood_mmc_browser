"""Test the actual x64 binary in a hidden window using only a loopback server."""
import ctypes as c
from ctypes import wintypes as w
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
import sqlite3
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time

user = c.WinDLL("user32", use_last_error=True)
user.SetProcessDpiAwarenessContext(c.c_void_p(-4))
user.FindWindowExW.argtypes = [w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR]
user.FindWindowExW.restype = w.HWND
user.SendMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
user.SendMessageW.restype = w.LPARAM
user.PostMessageW.argtypes = user.SendMessageW.argtypes
user.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
user.GetClientRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
user.ClientToScreen.argtypes = [w.HWND, c.POINTER(w.POINT)]
user.GetDpiForWindow.argtypes = [w.HWND]
user.GetClassLongPtrW.argtypes = [w.HWND, c.c_int]
user.GetClassLongPtrW.restype = c.c_size_t
user.GetWindowTextW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
user.GetDlgItem.argtypes = [w.HWND, c.c_int]
user.GetDlgItem.restype = w.HWND
requests = []


class Page(BaseHTTPRequestHandler):
    def do_GET(self):
        requests.append(self.path)
        if self.path in ("/redirect", "/www-loop"):
            self.send_response(302)
            self.send_header("Location", "/three" if self.path == "/redirect" else
                             f"http://add-www.test:{self.server.server_port}/www-loop")
            self.end_headers()
            return
        mime = "text/html"
        body = ("<!doctype html><meta charset=utf-8><title>Loading</title>"
                "<script>document.title = 'JS ' + location.pathname + ' č';</script>").encode()
        if self.path in ("/cache-warm", "/cache-test"):
            # The probe is absent from the hard reload. Only eviction can refresh it.
            if self.path == "/cache-warm":
                body += b'<script src="/probe.js"></script>'
            body += b'<script src="/cached.js"></script>'
        elif self.path in ("/probe.js", "/cached.js"):
            mime, body = "application/javascript", b"/* cache test */"
        elif self.path == "/filter":
            body = b"""<!doctype html><title>Filter test</title>
                <div class="ad-slot">Sample banner</div>
                <script src="/ads/banner.js?v=1"></script>
                <script src="/article.js?source=doubleclick.net"></script>
                <script>
                window.addEventListener('load', () => setInterval(() => {
                    const hidden = getComputedStyle(document.querySelector('.ad-slot')).display === 'none';
                    const status = !window.article ? 'broken' :
                        hidden && !window.banner ? 'blocked' :
                        !hidden && window.banner ? 'allowed' : 'pending';
                    document.title = status + ' ' + location.hostname;
                }, 75));
                </script>"""
        elif self.path.startswith("/ads/banner.js"):
            mime, body = "application/javascript", b"window.banner = true;"
        elif self.path.startswith("/article.js"):
            mime, body = "application/javascript", b"window.article = true;"
        elif self.path == "/download":
            mime, body = "application/octet-stream", b"Pulse test file"
        elif self.path in ("/cookie", "/private", "/check"):
            cookie = self.headers.get("Cookie", "")
            body = f"<title>{self.path} {cookie or 'empty'}</title>".encode()
        self.send_response(404 if self.path == "/missing" else 200)
        if self.path == "/download":
            self.send_header("Content-Disposition", 'attachment; filename="pulse-test.txt"')
        if self.path == "/cookie":
            self.send_header("Set-Cookie", "pulse=normal; Max-Age=600; Path=/")
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        cacheable = self.path in ("/probe.js", "/cached.js")
        self.send_header("Cache-Control", "public, max-age=3600" if cacheable else "no-store")
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass  # A tab can be closed while its favicon request is in flight.

    def log_message(self, *_):
        pass


def smoke(exe, base, profile, restart=False, private=False):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    env = dict(os.environ, WEBVIEW2_USER_DATA_FOLDER=profile, PULSE_TIMINGS="1")
    # Keep DNS failures and refused connections local to this WebView2 profile.
    env["WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS"] = (
        '--no-proxy-server --host-resolver-rules="MAP add-www.test ~NOTFOUND,'
        'MAP grandsverc.com ~NOTFOUND,MAP www.grandsverc.com ~NOTFOUND,'
        'MAP www.add-www.test 127.0.0.1,MAP www.strip-www.test 127.0.0.2,'
        'MAP strip-www.test 127.0.0.1,MAP keep-www.test 127.0.0.1,MAP www.keep-www.test 127.0.0.1"')
    proc = subprocess.Popen([exe] + (["--private"] if private else []), startupinfo=startup, env=env)
    hwnd = None

    def find(cls="PulseBrowser", caption=None):
        h = None
        while True:
            h = user.FindWindowExW(None, h, cls, caption)
            if not h:
                return None
            pid = w.DWORD()
            user.GetWindowThreadProcessId(h, c.byref(pid))
            if pid.value == proc.pid:
                return h

    def title():
        text = c.create_unicode_buffer(512)
        if hwnd:
            user.GetWindowTextW(hwnd, text, len(text))
        return text.value

    def wait(label, condition):
        until = time.monotonic() + 15
        while time.monotonic() < until:
            if proc.poll() is not None:
                raise RuntimeError(f"Exited {proc.returncode} during {label}")
            result = condition()
            if result:
                print("PASS", label, flush=True)
                return result
            time.sleep(.05)
        raise TimeoutError(f"{label}: title={title()!r}, requests={requests}")

    try:
        hwnd = wait("window", find)
        if not user.GetClassLongPtrW(hwnd, -14) or not user.GetClassLongPtrW(hwnd, -34):
            raise RuntimeError("Missing large or small Pulse window icon")
        print("PASS Pulse window icons")
        edit = wait("address bar", lambda: user.FindWindowExW(hwnd, None, "Edit", None))
        if not restart:
            wait("new tab", lambda: title().startswith("New tab"))
        dpi = user.GetDpiForWindow(hwnd)
        rect = w.RECT()
        user.GetClientRect(hwnd, c.byref(rect))
        width = round(rect.right * 96 / dpi)

        def coords_at(x, y):
            return round(x*dpi/96) | (round(y*dpi/96) << 16)

        def click(x, y, msg=0x201):
            coords = coords_at(x, y)
            user.PostMessageW(hwnd, msg, 1, coords)
            user.PostMessageW(hwnd, msg+1, 0, coords)

        def type_address(value, field=edit):
            text = c.create_unicode_buffer(value)
            user.SendMessageW(field, 0xC, 0, c.addressof(text))

        def key(vk):
            user.PostMessageW(edit, 0x100, vk, 1)
            user.PostMessageW(edit, 0x101, vk, 0xC0000001)

        def page(path):
            wait("JavaScript " + path, lambda: title().startswith("JS " + path + " č"))

        history_file = Path(profile) / "Pulse-History.tsv"

        def history():
            if not history_file.exists():
                return []
            return [line.split("\t") for line in history_file.read_text(encoding="utf-8").splitlines()]

        def dialog():
            return find("#32770", "History – Pulse")

        def open_history():
            click(width-180, 64)
            window = wait("history dialog", dialog)
            results = wait("history list", lambda: user.GetDlgItem(window, 102))
            return window, lambda: user.SendMessageW(results, 0x1004, 0, 0)  # LVM_GETITEMCOUNT

        def vault_test():
            # Only synthetic credentials in this isolated, disposable profile.
            master = "Smoke test master 548!č"
            password = "Synthetic secret 1786"
            click(width-218, 64)
            vault = wait("password dialog", lambda: find("#32770", "Passwords – Pulse"))
            def field(index):
                return user.GetDlgItem(vault, index)
            def command(index):
                user.PostMessageW(vault, 0x111, index, 0)
            def status(index):
                buf = c.create_unicode_buffer(256)
                user.SendMessageW(field(index), 0xD, len(buf), c.addressof(buf))
                return buf.value
            wait("master fields ready", lambda: field(201) and (restart or field(202)) and field(2))
            if restart:
                type_address("wrong password for test", field(201))
                command(1)
                wait("incorrect master rejected", lambda: "Wrong master" in status(211))
            else:
                type_address(master, field(202))
            type_address(master, field(201))
            command(1)
            # The list is created before the input controls and the first refresh.
            # Wait for the final status so refresh cannot erase our synthetic input.
            wait("unlocked vault", lambda: field(211) and status(211).startswith("New account."))
            listing = field(203)
            if not restart:
                for i, text in enumerate(("accounts.example.test", "Test User č", password), 204):
                    type_address(text, field(i))
                command(1)
            wait("one saved login", lambda: user.SendMessageW(listing, 0x18B, 0, 0) == 1)
            user.SendMessageW(listing, 0x186, 0, 0)
            command(203 | (1 << 16))
            command(208)
            wait("explicit password reveal", lambda: status(210) == password)
            if restart:
                command(209)
                confirm = wait("confirm deletion", lambda: find("#32770", "Delete account"))
                user.PostMessageW(confirm, 0x111, 6, 0)
                wait("login removed", lambda: user.SendMessageW(listing, 0x18B, 0, 0) == 0)
            else:
                user.PostMessageW(vault, 6, 0, 0)  # WM_ACTIVATE / WA_INACTIVE
                wait("hide when inactive", lambda: not status(210))
            command(2)
            wait("lock vault", lambda: not find("#32770", "Passwords – Pulse"))
            contents = (Path(profile) / "Pulse-Vault.db").read_bytes()
            for value in (master, password, "accounts.example.test", "Test User č"):
                if value.encode() in contents or value.encode("utf-16-le") in contents:
                    raise RuntimeError("Plaintext in vault")
            print("PASS encrypted storage")

        def action(code):
            user.PostMessageW(hwnd, 0x8001, code, 0)  # RunAction, as posted by WebView2

        def rows(table):
            with sqlite3.connect(Path(profile) / "Pulse-Browser.db") as db:
                return db.execute(f"SELECT * FROM {table} ORDER BY rowid").fetchall()

        def place_tabs(left, cancel=False):
            action(23)
            settings = wait("tab settings", lambda: find("#32770", "Settings – Pulse"))
            box = wait("sidebar checkbox", lambda: user.GetDlgItem(settings, 305))
            wait("current position", lambda: user.GetDlgItem(settings, 2) and
                 user.SendMessageW(box, 0xF0, 0, 0) == int(not left))
            assert user.SendMessageW(user.GetDlgItem(settings, 306), 0xF0, 0, 0) == 0
            user.SendMessageW(box, 0xF1, int(left), 0)
            user.PostMessageW(settings, 0x111, 2 if cancel else 1, 0)
            wait("tab settings closed", lambda: not find("#32770", "Settings – Pulse"))
            assert rows("prefs")[0][5] == int(left != cancel)

        def load(path):
            type_address(base + path)
            key(13)

        if private:
            before = (history(), rows("tabs"), rows("bookmarks"))
            load("/private")
            wait("private window has isolated cookies", lambda: title().startswith("/private empty") and "(Private)" in title())
            click(80, 104)
            user.PostMessageW(hwnd, 0x10, 0, 0)
            assert proc.wait(timeout=10) == 0
            assert (history(), rows("tabs"), rows("bookmarks")) == before
            print("PASS private history, session and bookmarks unchanged")
            return

        if restart:
            page("/restored")
            assert len(rows("tabs")) == 2 and rows("tabs")[1][1] == 1
            assert rows("prefs")[0][1] == 1 and len(rows("bookmarks")) == 1
            assert rows("prefs")[0][5] == 1
            click(50, 108)
            page("/background")
            place_tabs(False)
            click(265, 23)
            page("/restored")
            click(50, 23)
            page("/background")
            click(130, 104)
            page("/one")
            click(80, 104)
            wait("remove saved bookmark", lambda: not rows("bookmarks"))
            load("/check")
            wait("cookie persists before clearing", lambda: title().startswith("/check pulse=normal"))
            action(22)
            ask = wait("confirm clearing cookies", lambda: find("#32770", "Clear cookies and cache"))
            user.PostMessageW(ask, 0x111, 6, 0)
            def result_dialog():
                return find("#32770", "Cookies and cache – Pulse")
            done = wait("clear cookies and cache", result_dialog)
            ok = wait("confirmation ready", lambda: user.FindWindowExW(done, None, "Button", None))
            user.PostMessageW(ok, 0xF5, 0, 0)  # BM_CLICK
            wait("close confirmation", lambda: not result_dialog())
            key(0x74)
            wait("cookie gone", lambda: title().startswith("/check empty"))
        vault_test()

        if restart:
            window, count = open_history()
            wait("history across restarts", lambda: count() == len(history()) >= 3)
            user.PostMessageW(window, 0x111, 103, 0)  # Clear
            confirm = wait("confirm clearing", lambda: find("#32770", "Clear history"))
            user.PostMessageW(confirm, 0x111, 6, 0)  # IDYES
            wait("clear history", lambda: count() == 0 and not history_file.exists())
            user.PostMessageW(window, 0x111, 2, 0)
            wait("close history", lambda: not dialog())
            action(23)
            settings = wait("reopen settings", lambda: find("#32770", "Settings – Pulse"))
            checkbox = wait("restore option", lambda: user.GetDlgItem(settings, 2) and user.GetDlgItem(settings, 304))
            user.SendMessageW(checkbox, 0xF1, 0, 0)  # BM_SETCHECK / BST_UNCHECKED
            user.PostMessageW(settings, 0x111, 1, 0)
            wait("disable session restore", lambda: rows("prefs")[0][2] == 0 and not rows("tabs"))
            user.PostMessageW(hwnd, 0x10, 0, 0)
            if proc.wait(timeout=10) != 0:
                raise RuntimeError("Unclean exit")
            assert not rows("tabs")
            print("PASS clean exit")
            return

        type_address(base + "/one")
        time.sleep(1)
        if requests or history():
            raise RuntimeError("The warm-up sent the typed address")
        key(13)
        page("/one")
        type_address(base + "/two")
        key(13)
        page("/two")
        click(26, 64)
        page("/one")
        click(64, 64)
        page("/two")
        visits = requests.count("/two")
        key(0x74)
        wait("F5 reload", lambda: requests.count("/two") > visits)
        click(246, 22)
        wait("tab strip plus opens second tab", lambda: title().startswith("New tab"))
        type_address(base + "/missing")
        key(13)
        page("/missing")
        type_address(base + "/redirect")
        key(13)
        page("/three")
        click(min(466, width-26), 22)
        wait("plus follows the last tab", lambda: title().startswith("New tab"))
        def game_address():
            buf = c.create_unicode_buffer(256)
            user.SendMessageW(edit, 0xD, len(buf), c.addressof(buf))
            return buf.value in ("https://grandsverc.com/", "https://www.grandsverc.com/")
        click(width//2, (round(rect.bottom * 96 / dpi) + 121)//2)
        wait("game card opens Grand sverc in this tab", game_address)
        action(2)
        page("/three")
        click(50, 23)
        page("/two")
        click(50, 23, 0x207)
        page("/three")
        click(width-26, 64)
        wait("new tab with games", lambda: title().startswith("New tab"))
        type_address(base + "/draft")
        click(265, 23, 0x207)
        page("/three")
        time.sleep(.25)
        if "/draft" in requests:
            raise RuntimeError("Closed tab navigated to draft")

        expected = ["http://" + base + "/" + path for path in ("three", "two", "one")]
        wait("recent visits across tabs, excluding errors and redirects",
             lambda: [row[0] for row in history()] == expected)
        if any(len(row) != 3 or len(row[1]) != 16 for row in history()):
            raise RuntimeError(f"Bad history format: {history()!r}")
        window, count = open_history()
        wait("no duplicates or drafts", lambda: count() == 3)
        search = user.GetDlgItem(window, 101)
        type_address("no matching page", search)
        wait("empty filter result", lambda: count() == 0)
        type_address(base, search)
        wait("filter history by URL", lambda: count() == 3)
        type_address("JS /ONE č", search)
        wait("filter history by title", lambda: count() == 1)
        user.PostMessageW(window, 0x111, 1, 0)  # Open
        page("/one")
        wait("reopened page moves to top", lambda: history()[0][0] == expected[-1])
        click(80, 104)
        wait("bookmark current URL", lambda: rows("bookmarks") == [(expected[-1], "JS /one č")])
        action(23)
        settings = wait("settings", lambda: find("#32770", "Settings – Pulse"))
        wait("settings ready", lambda: user.GetDlgItem(settings, 303) and user.GetDlgItem(settings, 2))
        game = user.GetDlgItem(settings, 306)
        assert game and user.SendMessageW(game, 0xF0, 0, 0) == 1
        user.SendMessageW(game, 0xF1, 0, 0)
        user.SendMessageW(user.GetDlgItem(settings, 301), 0x14E, 1, 0)
        type_address("http://" + base + "/home", user.GetDlgItem(settings, 302))
        type_address(profile, user.GetDlgItem(settings, 303))
        user.PostMessageW(settings, 0x111, 1, 0)
        wait("saved settings", lambda: rows("prefs") and rows("prefs")[0][1] == 1)
        assert rows("prefs")[0][6] == 0
        print("PASS 80% game mode enabled after migration, native resolution saved")
        click(246, 22)
        page("/home")
        load("/closed")
        page("/closed")
        click(265, 23, 0x207)
        page("/one")
        action(18)
        page("/closed")
        # A download can end the document navigation with CONNECTION_ABORTED.
        port = base.split(":")[1]
        type_address(f"http://keep-www.test:{port}/download")
        key(13)
        download = Path(profile) / "pulse-test.txt"
        wait("download in configured folder", lambda: download.exists() and download.read_bytes() == b"Pulse test file")
        click(265, 23, 0x207)
        page("/one")

        def filter_page(host, status):
            type_address("http://" + host + ":" + base.split(":")[1] + "/filter")
            key(13)
            wait("AdBlock " + status + " on " + host,
                 lambda: title().startswith(status + " " + host))

        assert requests.count("/download") == 1
        for original, alternate in [("add-www.test", "www.add-www.test"),
                                    ("www.strip-www.test", "strip-www.test")]:
            suffix = f":{port}/retry/{original}?q=a%2Fb#section"
            type_address("http://" + original + suffix)
            key(13)
            wait("www retry to " + alternate,
                 lambda: history()[0][0] == "http://" + alternate + suffix)
            assert requests.count("/retry/" + original + "?q=a%2Fb") == 1
            assert all(row[0] != "http://" + original + suffix for row in history())
        missing = requests.count("/missing")
        type_address(f"http://keep-www.test:{port}/missing")
        key(13)
        page("/missing")
        time.sleep(.25)
        assert requests.count("/missing") == missing + 1
        print("PASS HTTP 404 keeps original host")
        # The alternate redirects back to the original, unresolvable name.
        type_address(f"http://add-www.test:{port}/www-loop")
        key(13)
        wait("www alternate reached", lambda: "/www-loop" in requests)
        wait("redirect back to failing name", lambda: title().startswith("add-www.test"))
        time.sleep(.5)
        assert requests.count("/www-loop") == 1
        print("PASS no www redirect loop")

        banner = "/ads/banner.js?v=1"
        filter_page("127.0.0.1", "blocked")
        if banner in requests:
            raise RuntimeError("Banner request reached the server despite AdBlock")
        click(width-103, 64)
        wait("site exception reloads and restores the banner",
             lambda: title().startswith("allowed 127.0.0.1"))
        if requests.count(banner) != 1:
            raise RuntimeError("Expected exactly one banner request")
        click(width-26, 64)
        page("/home")
        filter_page("localhost", "blocked")
        filter_page("127.0.0.1", "allowed")
        click(width-103, 64)
        wait("AdBlock re-enabled", lambda: title().startswith("blocked 127.0.0.1"))
        if requests.count(banner) != 2:
            raise RuntimeError("Per-site request filtering failed")
        load("/cookie")
        wait("set cookie", lambda: title().startswith("/cookie "))
        load("/cache-warm")
        wait("cache primed", lambda: "/probe.js" in requests and "/cached.js" in requests)
        load("/cache-test")
        wait("cached page ready", lambda: history()[0][0].endswith("/cache-test"))
        assert requests.count("/cached.js") == 1
        action(26)  # HardReload, as posted by WebView2 for Ctrl+F5.
        wait("Ctrl+F5 fetches fresh resources", lambda: requests.count("/cached.js") == 2)
        assert requests.count("/cache-test") == 2
        load("/cache-warm")
        wait("Ctrl+F5 evicts other cached resources", lambda: requests.count("/probe.js") == 2)
        click(width-294, 64)  # Network in the top toolbar
        network = wait("Network window", lambda: find("#32770", "Network – Pulse"))
        listing = wait("Network list", lambda: user.GetDlgItem(network, 402))
        def network_ready():
            buf = c.create_unicode_buffer(256)
            user.SendMessageW(user.GetDlgItem(network, 401), 0xD, len(buf), c.addressof(buf))
            return "Page load" in buf.value and " B" in buf.value and user.SendMessageW(listing, 0x1004, 0, 0)
        wait("Network shows page, scripts, size and timing", lambda: network_ready() >= 3)
        assert requests.count("/cache-warm") == 2 and requests.count("/probe.js") == 2
        load("/check")
        wait("normal cookie available", lambda: title().startswith("/check pulse=normal"))
        wait("Network follows navigation", lambda: 0 < network_ready() < 3)
        user.PostMessageW(network, 0x111, 2, 0)
        wait("Network closed", lambda: not find("#32770", "Network – Pulse"))
        smoke(exe, base, profile, private=True)
        click(50, 23)
        wait("select background tab", lambda: "127.0.0.1" in title())
        load("/background")
        page("/background")
        click(265, 23)
        wait("select second tab", lambda: title().startswith("/check pulse=normal"))
        load("/restored")
        page("/restored")
        visits = requests.count("/restored")
        place_tabs(True, cancel=True)
        place_tabs(True)
        click(width-294, 25)
        network = wait("Network icon with sidebar tabs", lambda: find("#32770", "Network – Pulse"))
        user.PostMessageW(network, 0x111, 2, 0)
        wait("Network closed with sidebar tabs", lambda: not find("#32770", "Network – Pulse"))
        click(50, 187)  # Sidebar plus below two tabs.
        page("/home")
        click(min(232, max(152, width // 5))-25, 188)  # Third tab's close button.
        page("/restored")
        click(50, 108)
        page("/background")
        point = w.POINT(round(50*dpi/96), round(108*dpi/96))
        assert user.ClientToScreen(hwnd, c.byref(point))
        user.PostMessageW(hwnd, 0x20A, (-120 & 0xFFFF) << 16,
                          (point.x & 0xFFFF) | ((point.y & 0xFFFF) << 16))
        page("/restored")
        for start, end in [(148, 108), (108, 148)]:
            user.PostMessageW(hwnd, 0x201, 1, coords_at(50, start))
            user.PostMessageW(hwnd, 0x200, 1, coords_at(50, end))
            user.PostMessageW(hwnd, 0x202, 0, coords_at(50, end))
            click(50, start)
            page("/background")
            click(50, end)
            page("/restored")
        assert requests.count("/restored") == visits
        print("PASS sidebar plus, close, wheel and drag without reloading")
        type_address(base + "/unsent-draft")
        user.PostMessageW(hwnd, 0x10, 0, 0)
        if proc.wait(timeout=10) != 0:
            raise RuntimeError("Unclean exit")
        print("PASS clean exit")
    finally:
        if proc.poll() is None:
            if hwnd:
                user.PostMessageW(hwnd, 0x10, 0, 0)
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    with ThreadingHTTPServer(("127.0.0.1", 0), Page) as server:
        worker = threading.Thread(target=server.serve_forever)
        worker.start()
        try:
            with tempfile.TemporaryDirectory(prefix="Pulse-test-", ignore_cleanup_errors=True) as profile:
                exe = str(Path(sys.argv[1]).resolve())
                base = f"127.0.0.1:{server.server_port}"
                # Upgrade a profile created before tab positioning was available.
                with sqlite3.connect(Path(profile) / "Pulse-Browser.db") as db:
                    db.execute("CREATE TABLE prefs(id INTEGER PRIMARY KEY, engine INTEGER, "
                               "restore INTEGER, home TEXT, folder TEXT)")
                    db.execute("INSERT INTO prefs VALUES (1, 0, 1, '', '')")
                db.close()
                smoke(exe, base, profile)
                smoke(exe, base, profile, restart=True)
                time.sleep(1)
        finally:
            server.shutdown()
            worker.join()
