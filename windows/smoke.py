"""Test the actual x64 binary in a hidden window using only a loopback server."""
import ctypes as c
from ctypes import wintypes as w
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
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
user.GetDpiForWindow.argtypes = [w.HWND]
user.GetWindowTextW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
user.GetDlgItem.argtypes = [w.HWND, c.c_int]
user.GetDlgItem.restype = w.HWND
requests = []


class Page(BaseHTTPRequestHandler):
    def do_GET(self):
        requests.append(self.path)
        if self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "/three")
            self.end_headers()
            return
        mime = "text/html"
        body = ("<!doctype html><meta charset=utf-8><title>Loading</title>"
                "<script>document.title = 'JS ' + location.pathname + ' č';</script>").encode()
        if self.path == "/filter":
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
        self.send_response(404 if self.path == "/missing" else 200)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass  # A tab can be closed while its favicon request is in flight.

    def log_message(self, *_):
        pass


def smoke(exe, base, profile, restart=False):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    env = dict(os.environ, WEBVIEW2_USER_DATA_FOLDER=profile, PULSE_TIMINGS="1")
    proc = subprocess.Popen([exe], startupinfo=startup, env=env)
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
        edit = wait("address bar", lambda: user.FindWindowExW(hwnd, None, "Edit", None))
        wait("new tab", lambda: title().startswith("New tab"))
        dpi = user.GetDpiForWindow(hwnd)
        rect = w.RECT()
        user.GetClientRect(hwnd, c.byref(rect))
        width = round(rect.right * 96 / dpi)

        def click(x, y, msg=0x201):
            coords = round(x*dpi/96) | (round(y*dpi/96) << 16)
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

        if restart:
            window, count = open_history()
            wait("history across restarts", lambda: count() == len(history()) >= 3)
            user.PostMessageW(window, 0x111, 103, 0)  # Clear
            confirm = wait("confirm clearing", lambda: find("#32770", "Clear history"))
            user.PostMessageW(confirm, 0x111, 6, 0)  # IDYES
            wait("clear history", lambda: count() == 0 and not history_file.exists())
            user.PostMessageW(window, 0x111, 2, 0)
            wait("close history", lambda: not dialog())
            user.PostMessageW(hwnd, 0x10, 0, 0)
            if proc.wait(timeout=10) != 0:
                raise RuntimeError("Unclean exit")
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
        click(width-26, 64)
        wait("second tab", lambda: title().startswith("New tab"))
        type_address(base + "/missing")
        key(13)
        page("/missing")
        type_address(base + "/redirect")
        key(13)
        page("/three")
        click(50, 23)
        page("/two")
        click(50, 23, 0x207)
        page("/three")
        click(width-26, 64)
        wait("new blank tab", lambda: title().startswith("New tab"))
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

        def filter_page(host, status):
            type_address("http://" + host + ":" + base.split(":")[1] + "/filter")
            key(13)
            wait("AdBlock " + status + " on " + host,
                 lambda: title().startswith(status + " " + host))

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
        wait("filter test in a new tab", lambda: title().startswith("New tab"))
        filter_page("localhost", "blocked")
        filter_page("127.0.0.1", "allowed")
        click(width-103, 64)
        wait("AdBlock re-enabled", lambda: title().startswith("blocked 127.0.0.1"))
        if requests.count(banner) != 2:
            raise RuntimeError("Per-site request filtering failed")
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
                smoke(exe, base, profile)
                smoke(exe, base, profile, restart=True)
                time.sleep(1)
        finally:
            server.shutdown()
            worker.join()
