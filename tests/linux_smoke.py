"""Run from Pulse with dbus-run-session -- xvfb-run -a python3 ../tests/linux_smoke.py."""
import ctypes as c
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import sqlite3
import subprocess as sp
import tempfile
import threading
import time

requests = []


class Page(BaseHTTPRequestHandler):
    def do_GET(self):
        requests.append((self.path, self.headers.get("Cookie")))
        body = f"<title>Page {self.path}</title><p>Pulse sample text</p>".encode()
        self.send_response(200)
        cacheable = self.path in ("/cached.js", "/probe.js")
        if cacheable:
            body = b"/* cache test */"
            self.send_header("Content-Type", "application/javascript")
        elif self.path == "/download":
            body = b"Pulse download test"
            self.send_header("Content-Disposition", 'attachment; filename="pulse-test.txt"')
            self.send_header("Content-Type", "application/octet-stream")
        else:
            self.send_header("Content-Type", "text/html")
            if self.path == "/cache-warm":
                body += b'<script src="/probe.js"></script>'
            if self.path in ("/cache-warm", "/cache-test"):
                body += b'<script src="/cached.js"></script>'
        if self.path == "/first":
            self.send_header("Set-Cookie", "pulse=normal; Path=/")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "public, max-age=3600" if cacheable else "no-store")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


def x(*args):
    return sp.run(["xdotool", *args], capture_output=True, text=True).stdout.strip()


def wait(name, check):
    end = time.monotonic() + 10
    while time.monotonic() < end:
        if proc.poll() is not None:
            raise RuntimeError(f"Exited {proc.returncode} during {name}")
        value = check()
        if value:
            print("PASS", name)
            return value
        time.sleep(.1)
    raise RuntimeError(f"{name}, requests={requests}")


def key(keys):
    x("key", "--clearmodifiers", keys)
    time.sleep(.2)


def focus(pattern):
    wid = wait(pattern, lambda: x("search", "--onlyvisible", "--name", pattern))
    x("windowfocus", wid)
    time.sleep(.2)
    return wid


def start():
    global proc
    proc = sp.Popen(["./pulse"])
    return focus("^Pulse$")


def go(route):
    key("ctrl+l")
    x("type", "--delay", "4", base + route)
    key("Return")
    wait(route, lambda: any(url == route for url, cookie in requests))
    time.sleep(.25)


def rows(table):
    with sqlite3.connect(db) as conn:
        return conn.execute(f"SELECT * FROM {table} ORDER BY rowid").fetchall()


def close_window(wid):
    # Send WM_DELETE_WINDOW even when running Xvfb without a window manager.
    lib = c.CDLL("libX11.so.6")
    lib.XOpenDisplay.restype = c.c_void_p
    display = c.c_void_p(lib.XOpenDisplay(None))
    protocols = lib.XInternAtom(display, b"WM_PROTOCOLS", 0)
    delete = lib.XInternAtom(display, b"WM_DELETE_WINDOW", 0)
    event = (c.c_long * 24)(33, 0, 1, display.value, int(wid), protocols, 32, delete, 0)
    lib.XSendEvent(display, int(wid), 0, 0, c.byref(event))
    lib.XCloseDisplay(display)


with ThreadingHTTPServer(("127.0.0.1", 0), Page) as server, tempfile.TemporaryDirectory() as home:
    os.environ.update(HOME=home, XDG_DATA_HOME=home, XDG_CACHE_HOME=home, XDG_CONFIG_HOME=home)
    db = Path(home, "pulse", "Pulse-Browser.db")
    history = db.with_name("history.tsv")
    base = f"127.0.0.1:{server.server_port}"
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        main = start()
        go("/first")
        geometry = dict(line.split("=", 1) for line in
                        x("getwindowgeometry", "--shell", main).splitlines())
        x("mousemove", "--window", main, str(int(geometry["WIDTH"]) - 26), "22")
        x("click", "1")
        # A new tab has a fresh address bar. Closing it must leave the first page open.
        key("ctrl+w")
        wait("tab strip plus keeps the first page", lambda: x("search", "--onlyvisible", "--name", "^Pulse$"))
        key("ctrl+d")
        wait("bookmark", lambda: len(rows("bookmarks")) == 1)
        key("ctrl+f")
        x("type", "sample")
        key("Return")
        key("Escape")
        key("ctrl+comma")
        focus("^Settings")
        key("alt+g")
        key("Return")
        wait("game mode defaults on and can be disabled", lambda: rows("prefs") and rows("prefs")[0][6] == 0)
        x("windowfocus", main)
        key("ctrl+t")
        go("/second")
        assert ("/second", "pulse=normal") in requests
        key("ctrl+w")
        key("ctrl+shift+t")
        wait("reopen", lambda: requests.count(("/second", "pulse=normal")) == 2)
        key("ctrl+shift+n")
        focus(r"^Pulse \(Private\)")
        go("/private")
        assert ("/private", None) in requests
        key("ctrl+d")
        key("ctrl+w")
        x("windowfocus", main)
        assert "/private" not in history.read_text() and len(rows("bookmarks")) == 1
        print("PASS isolated private window")
        go("/cache-warm")
        wait("cache primed", lambda: ("/probe.js", "pulse=normal") in requests)
        go("/cache-test")
        assert requests.count(("/cached.js", "pulse=normal")) == 1
        key("ctrl+F5")
        wait("Ctrl+F5 refreshes resources and keeps cookies",
             lambda: requests.count(("/cached.js", "pulse=normal")) == 2)
        assert requests.count(("/cache-test", "pulse=normal")) == 2
        go("/cache-warm")
        wait("Ctrl+F5 evicts other cached resources",
             lambda: requests.count(("/probe.js", "pulse=normal")) == 2)
        key("ctrl+shift+e")
        focus("^Network")
        time.sleep(1.1)
        assert requests.count(("/cache-warm", "pulse=normal")) == 2
        assert requests.count(("/probe.js", "pulse=normal")) == 2
        key("Escape")
        wait("Network closed", lambda: not x("search", "--onlyvisible", "--name", "^Network"))
        x("windowfocus", main)
        go("/download")
        focus("^Downloads")
        wait("download", lambda: any(p.read_bytes() == b"Pulse download test"
                                    for p in Path(home).rglob("pulse-test.txt")))
        key("Escape")
        x("windowfocus", main)
        key("ctrl+j")
        focus("^Downloads")
        key("Escape")
        x("windowfocus", main)
        key("ctrl+shift+Delete")
        focus("^Clear cookies and cache")
        key("Tab")
        key("Return")
        focus("^Pulse message")
        key("Return")
        x("windowfocus", main)
        go("/last")
        assert ("/last", None) in requests
        print("PASS cookies cleared")
        key("ctrl+comma")
        focus("^Settings")
        key("alt+l")
        key("Return")
        wait("left sidebar saved", lambda: rows("prefs") and rows("prefs")[0][5] == 1)
        assert rows("prefs")[0][6] == 0
        x("windowfocus", main)
        key("ctrl+l")
        x("type", base + "/draft")
        close_window(main)
        assert proc.wait(timeout=6) == 0
        assert rows("tabs") == [("http://" + base + "/first", 0), ("http://" + base + "/last", 1)]
        print("PASS saved open tabs without drafts")
        main = start()
        wait("restore selected page", lambda: sum(path == "/last" for path, _ in requests) == 2)
        assert rows("prefs")[0][6] == 0
        assert sum(path == "/first" for path, _ in requests) == 1
        x("mousemove", "--window", main, "54", "26")
        x("click", "1")
        wait("deferred background tab", lambda: sum(path == "/first" for path, _ in requests) == 2)
        key("ctrl+d")
        wait("remove bookmark", lambda: not rows("bookmarks"))
        x("mousemove", "--window", main, "75", str(int(geometry["HEIGHT"]) - 25))
        x("click", "1")
        key("ctrl+w")
        key("ctrl+comma")
        focus("^Settings")
        key("alt+l")
        key("Return")
        wait("return tabs to top", lambda: rows("prefs")[0][5] == 0)
        x("windowfocus", main)
        # Optional local DNS fixture. Map the original names to 127.0.0.2
        # (connection refused) and the alternatives to 127.0.0.1.
        if os.environ.get("PULSE_TEST_WWW") == "1":
            for original, alternate in [("add-www.test", "www.add-www.test"),
                                        ("www.strip-www.test", "strip-www.test")]:
                suffix = f":{server.server_port}/retry/{original}?q=a%2Fb#section"
                key("ctrl+l")
                x("type", "--delay", "4", "http://" + original + suffix)
                key("Return")
                wait("www retry to " + alternate,
                     lambda: history.read_text().startswith("http://" + alternate + suffix + "\t"))
                assert "http://" + original + suffix not in history.read_text()
                assert requests.count(("/retry/" + original + "?q=a%2Fb", None)) == 1
        close_window(main)
        assert proc.wait(timeout=6) == 0
        print("PASS clean exit")
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=5)
        server.shutdown()
