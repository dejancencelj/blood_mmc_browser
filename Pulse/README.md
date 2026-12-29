# Pulse 0.2

Pulse is a native Linux x86-64 browser. All application code and tests are Blood. The executable calls GTK 3 for widgets and WebKitGTK 4.1 for web rendering, networking and JavaScript. Those system libraries are separate projects written in other languages. Pulse has no Python, Qt or custom C bridge.

## Run

Extract the ZIP on a Debian 13 desktop and open a terminal in the extracted directory. Install the system packages if needed.

    sudo apt install libgtk-3-0t64 libwebkit2gtk-4.1-0 libgles2 bubblewrap xdg-dbus-proxy
    chmod +x pulse
    ./pulse

Use an ordinary desktop account with a working graphical session, D-Bus and user namespaces for WebKit's process sandbox. Keep WebKitGTK up to date. Restricted containers that block bubblewrap may terminate the browser when the renderer starts. This experimental build has not been security audited.

## Browse

Enter a URL or search and press Enter. Bare domains use HTTPS. Localhost and 127.0.0.1 default to HTTP. Search terms are sent to Brave Search on submission. Links that request a new window open in a new tab when initiated by the user. Drag tabs to reorder them.

Press **Ctrl+H** or click the clock to see the last 250 distinct URLs across tabs, most recent first. Filter by title or address and double-click a result or choose **Open** to revisit it in the current tab.

Pulse stores page titles, full URLs (including search terms) and last visit times as plain text in `$XDG_DATA_HOME/pulse/history.tsv`, normally `~/.local/share/pulse/history.tsv`. Choose **Clear history…** and confirm to delete that list. Cookies, cache and back/forward navigation in open tabs are unaffected.

| Keys | Action |
| --- | --- |
| Ctrl+L | Select the address |
| Ctrl+H | Open browsing history |
| Ctrl+T / Ctrl+W | Open / close a tab |
| Ctrl+Tab / Ctrl+Shift+Tab | Next / previous tab |
| Alt+Left / Alt+Right | Back / forward |
| Ctrl+R or F5 / Escape | Reload / stop |
| Ctrl+plus / Ctrl+minus / Ctrl+0 | Zoom in / out / reset |

## Performance

The start page uses native widgets. An untouched tab has no WebKit view. After the first edit, a one-shot timer gives GTK time to paint the character, then initializes a hidden view and wakes its web process without passing the typed text. Immediate submissions skip any pending preparation. Each tab reuses its view. WebKit shares the default network context and uses its back/forward page cache.

Run `PULSE_TIMINGS=1 ./pulse` to print durations in microseconds. The following measurements are from five launches under Xvfb on Debian 13 with a small loopback HTTP page containing JavaScript. The test entered a distinct address, waited two seconds for preparation, pressed Enter, then loaded another distinct address in the same tab.

| Measurement | Median | Range |
| --- | ---: | ---: |
| Entry into main to first GTK draw | 216 ms | 121–496 ms |
| Synchronous view preparation during typing | 198 ms | 169–533 ms |
| First submitted navigation after preparation | 156 ms | 107–235 ms |
| Second navigation in the same tab | 70 ms | 28–113 ms |

The draw clock excludes process launch and dynamic linking. Navigation starts after address validation and ends at WebKit's load-finished event. Preparation can briefly delay input. One immediate submission without the two-second wait took 664 ms from navigation start. These are local timings, not public internet speeds or time to visible web content.

The test container blocked bubblewrap user mapping. Only local test pages were used with WebKit sandboxing disabled for those tests. The distributed program explicitly enables the sandbox. Sandboxed browsing on a regular desktop still needs verification.

## Build and test

Install [Blood v0.0.26](https://github.com/anomalyco/blood/releases/tag/v0.0.26) and put the compiler on PATH. The release was built with Clang 19 and LLD.

    sudo apt install clang lld libgtk-3-dev libwebkit2gtk-4.1-dev
    blood check
    blood test
    blood lint
    blood build --release --opt 3 --lto thin

The native tests cover URL handling, Brave Search query escaping, history ordering, limits and deletion, tab cycling and zoom bounds. For a desktop smoke test, open a local HTML page served over HTTP, verify its title and script output, follow a link, navigate back, change zoom, then open and close a second tab. Restart with the same test profile and use Ctrl+H to find, reopen and clear the test pages.

- `browser.blood` contains the window, tab lifecycle, navigation, shortcuts and optional instrumentation.
- `desktop.blood` declares native library calls and callback signatures for Linux LP64.
- `history.blood` manages the local history file for both platforms. `history_dialog.blood` implements the GTK dialog.
- `main.blood` contains address classification, tab cycling and zoom rules.
- `package.blood` defines the executable and link dependencies.
