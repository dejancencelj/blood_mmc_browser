/* Native controls that share the GTK main loop with browser.blood.
 * Each process owns one notebook and one (ordinary or ephemeral) context. */
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include "state.h"
#include "game_gpu.h"

extern void pulse_open_page(GtkNotebook *book, GtkWidget *page, const char *url);
extern void pulse_downloads(GtkWindow *owner);
extern void pulse_network(GtkWindow *owner, GtkNotebook *tabs);
extern void pulse_network_started(WebKitWebView *, WebKitWebResource *, WebKitURIRequest *, gpointer);
extern void pulse_download_started(WebKitWebContext *, WebKitDownload *, PulsePrefs *);

static GtkNotebook *book;
static GtkWindow *window;
static PulseState *db;
static PulsePrefs prefs;
static WebKitWebContext *context;
static GQueue closed = G_QUEUE_INIT;
static gboolean private_mode;
static int restored, selected;

static gpointer get(gpointer obj, const char *key) { return g_object_get_data(obj, key); }
static GtkWidget *current(void) { return gtk_notebook_get_nth_page(book, gtk_notebook_get_current_page(book)); }
static const char *address(GtkWidget *page) {
    const char *deferred = get(page, "deferred");
    WebKitWebView *view = get(page, "view");
    if (deferred) return deferred;
    if (!view || get(page, "home")) return NULL;
    const char *uri = webkit_web_view_get_uri(view);
    return uri && pulse_valid_url(uri) ? uri : NULL;
}

static void notice(GtkWindow *owner, const char *msg) {
    GtkWidget *d = gtk_message_dialog_new(owner, GTK_DIALOG_MODAL, GTK_MESSAGE_INFO,
                                           GTK_BUTTONS_CLOSE, "%s", msg);
    gtk_window_set_title(GTK_WINDOW(d), "Pulse message");
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

int pulse_private(void) { return private_mode; }
int pulse_engine(void) { return prefs.engine; }

int pulse_connection_failure(const GError *error) {
    if (!error) return 0;
    if (error->domain == G_RESOLVER_ERROR) return TRUE;
    if (error->domain == WEBKIT_NETWORK_ERROR) return error->code == WEBKIT_NETWORK_ERROR_TRANSPORT;
    if (error->domain != G_IO_ERROR) return FALSE;
    switch (error->code) {
    case G_IO_ERROR_HOST_NOT_FOUND:
    case G_IO_ERROR_HOST_UNREACHABLE:
    case G_IO_ERROR_NETWORK_UNREACHABLE:
    case G_IO_ERROR_TIMED_OUT:
    case G_IO_ERROR_CONNECTION_REFUSED:
    case G_IO_ERROR_CONNECTION_CLOSED:
        return TRUE;
    default:
        return FALSE;
    }
}

static WebKitWebContext *web_context(void) {
    if (!context) {
        context = private_mode ? webkit_web_context_new_ephemeral() : g_object_ref(webkit_web_context_get_default());
        webkit_web_context_set_sandbox_enabled(context, TRUE);
        g_signal_connect(context, "download-started", G_CALLBACK(pulse_download_started), &prefs);
    }
    return context;
}

static void configure_game_scale(WebKitWebView *view) {
    WebKitUserContentManager *manager = webkit_web_view_get_user_content_manager(view);
    WebKitUserScript *script = get(manager, "pulse-game-scale");
    if (prefs.game_performance && !script) {
        const char *sites[] = {"https://grandsverc.com/*", "https://www.grandsverc.com/*", NULL};
        script = webkit_user_script_new(pulse_game_scale_script, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, sites, NULL);
        webkit_user_content_manager_add_script(manager, script);
        g_object_set_data_full(G_OBJECT(manager), "pulse-game-scale", script, (GDestroyNotify)webkit_user_script_unref);
    } else if (!prefs.game_performance && script) {
        webkit_user_content_manager_remove_script(manager, script);
        g_object_set_data(G_OBJECT(manager), "pulse-game-scale", NULL);
    }
}

static void game_acceleration(WebKitWebView *view, WebKitLoadEvent event, gpointer unused) {
    if (event != WEBKIT_LOAD_COMMITTED) return;
    const char *uri = webkit_web_view_get_uri(view);
    gboolean game = uri && (g_str_has_prefix(uri, "https://grandsverc.com/") ||
                            g_str_has_prefix(uri, "https://www.grandsverc.com/"));
    WebKitSettings *settings = webkit_web_view_get_settings(view);
    int saved = GPOINTER_TO_INT(get(view, "prior-gpu-policy"));
    if (game && !saved) {
        WebKitHardwareAccelerationPolicy policy = webkit_settings_get_hardware_acceleration_policy(settings);
        if (policy == WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER ||
            policy == WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS) return;
        g_object_set_data(G_OBJECT(view), "prior-gpu-policy", GINT_TO_POINTER(policy + 1));
        webkit_settings_set_hardware_acceleration_policy(settings, WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS);
    } else if (!game && saved) {
        webkit_settings_set_hardware_acceleration_policy(settings, saved - 1);
        g_object_set_data(G_OBJECT(view), "prior-gpu-policy", NULL);
    }
}

GtkWidget *pulse_view(void) {
    GtkWidget *view = webkit_web_view_new_with_context(web_context());
    configure_game_scale(WEBKIT_WEB_VIEW(view));
    g_signal_connect(view, "load-changed", G_CALLBACK(game_acceleration), NULL);
    g_signal_connect(view, "resource-load-started", G_CALLBACK(pulse_network_started), NULL);
    return view;
}

static void private_window(void) {
    char *args[] = {"/proc/self/exe", NULL};
    char **env = g_environ_setenv(g_get_environ(), "PULSE_PRIVATE", "1", TRUE);
    if (!g_spawn_async(NULL, args, env, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL))
        notice(window, "Could not open a private window.");
    g_strfreev(env);
}

static void cleared(GObject *manager, GAsyncResult *result, gpointer unused) {
    gboolean ok = webkit_website_data_manager_clear_finish(WEBKIT_WEBSITE_DATA_MANAGER(manager), result, NULL);
    notice(window, ok ? "Cookies and cache cleared." : "Could not clear cookies and cache.");
}

static void clear_data(void) {
    GtkWidget *ask = gtk_message_dialog_new(window, GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
        GTK_BUTTONS_YES_NO, "Clear cookies and cache for this profile? You may be signed out of websites.");
    gtk_window_set_title(GTK_WINDOW(ask), "Clear cookies and cache");
    gtk_dialog_set_default_response(GTK_DIALOG(ask), GTK_RESPONSE_NO);
    int response = gtk_dialog_run(GTK_DIALOG(ask));
    gtk_widget_destroy(ask);
    if (response != GTK_RESPONSE_YES) return;
    webkit_website_data_manager_clear(webkit_web_context_get_website_data_manager(web_context()),
        WEBKIT_WEBSITE_DATA_COOKIES | WEBKIT_WEBSITE_DATA_MEMORY_CACHE |
        WEBKIT_WEBSITE_DATA_DISK_CACHE | WEBKIT_WEBSITE_DATA_DOM_CACHE, 0, NULL, cleared, NULL);
}

static void cache_cleared(GObject *manager, GAsyncResult *result, gpointer data) {
    GWeakRef *request = data;
    WebKitWebView *view = g_weak_ref_get(request);
    gboolean ok = webkit_website_data_manager_clear_finish(WEBKIT_WEBSITE_DATA_MANAGER(manager), result, NULL);
    if (view && get(view, "hard-reload") == request) {
        g_object_set_data(G_OBJECT(view), "hard-reload", NULL);
        if (ok && gtk_widget_get_parent(GTK_WIDGET(view))) webkit_web_view_reload_bypass_cache(view);
    }
    g_clear_object(&view);
    g_weak_ref_clear(request);
    g_free(request);
    if (!ok) notice(window, "Could not clear the browser cache.");
}

static void hard_reload(void) {
    GtkWidget *page = current();
    WebKitWebView *view = get(page, "home") ? NULL : get(page, "view");
    if (view && get(view, "hard-reload")) return;
    GWeakRef *request = g_new(GWeakRef, 1);
    g_weak_ref_init(request, view);
    if (view) g_object_set_data(G_OBJECT(view), "hard-reload", request);
    webkit_website_data_manager_clear(webkit_web_context_get_website_data_manager(web_context()),
        WEBKIT_WEBSITE_DATA_MEMORY_CACHE | WEBKIT_WEBSITE_DATA_DISK_CACHE, 0, NULL, cache_cleared, request);
}

void pulse_home(GtkWidget *page) {
    if (*prefs.home) pulse_open_page(book, page, prefs.home);
}

static void home(void) {
    if (*prefs.home) pulse_home(current());
    else if (!get(current(), "home")) pulse_open_page(book, NULL, "");
    else gtk_widget_grab_focus(get(current(), "entry"));
}

void pulse_closed(GtkWidget *page) {
    if (gtk_notebook_get_n_pages(book) == 1) {
        if (!private_mode && prefs.restore) pulse_save_tabs(db, NULL, 0, -1);
        return;
    }
    const char *url = address(page);
    if (url) {
        g_queue_push_head(&closed, g_strdup(url));
        if (closed.length > 25) g_free(g_queue_pop_tail(&closed));
    }
}

static void reopen(void) {
    char *url = g_queue_pop_head(&closed);
    if (!url) return;
    pulse_open_page(book, NULL, url);
    g_free(url);
}

static gboolean save_session(GtkWidget *w, GdkEvent *event, gpointer unused) {
    if (!private_mode && prefs.restore && db) {
        int n = gtk_notebook_get_n_pages(book);
        const char **urls = g_new(const char *, n);
        for (int i = 0; i < n; ++i) urls[i] = address(gtk_notebook_get_nth_page(book, i));
        if (!pulse_save_tabs(db, urls, n, gtk_notebook_get_current_page(book)))
            notice(window, "Could not save open tabs.");
        g_free(urls);
    }
    return FALSE;
}

static void restore_tab(void *unused, const char *url, const char *title, int active) {
    if (restored) pulse_open_page(book, NULL, "");
    GtkWidget *page = current();
    g_object_set_data_full(G_OBJECT(page), "deferred", g_strdup(url), g_free);
    gtk_label_set_text(get(page, "title"), url);
    if (active) selected = restored;
    restored++;
}

static void load_tab(GtkNotebook *notebook, GtkWidget *page, guint index, gpointer unused) {
    char *uri = g_object_steal_data(G_OBJECT(page), "deferred");
    if (!uri) return;
    pulse_open_page(book, page, uri);
    g_free(uri);
}

static void position_tabs(void) {
    gtk_notebook_set_tab_pos(book, prefs.tabs_left ? GTK_POS_LEFT : GTK_POS_TOP);
    GtkWidget *plus = gtk_notebook_get_action_widget(book, GTK_PACK_END);
    gtk_button_set_label(GTK_BUTTON(plus), prefs.tabs_left ? "+  New tab" : "+");
}

void pulse_setup(GtkNotebook *notebook) {
    book = notebook;
    window = GTK_WINDOW(gtk_widget_get_toplevel(GTK_WIDGET(book)));
    private_mode = g_strcmp0(g_getenv("PULSE_PRIVATE"), "1") == 0;
    if (private_mode) gtk_window_set_title(window, "Pulse (Private)");
    char *dir = g_build_filename(g_get_user_data_dir(), "pulse", NULL);
    if (!private_mode) g_mkdir_with_parents(dir, 0700);
    char *path = g_build_filename(dir, "Pulse-Browser.db", NULL);
    db = pulse_state_open(path, private_mode, &prefs);
    position_tabs();
    g_free(path);
    g_free(dir);
    g_signal_connect(window, "delete-event", G_CALLBACK(save_session), NULL);
}

void pulse_startup(void) {
    if (!private_mode && prefs.restore) pulse_restore(db, restore_tab, NULL);
    if (restored) {
        gtk_notebook_set_current_page(book, selected);
        load_tab(book, current(), selected, NULL);
    } else pulse_home(current());
    g_signal_connect_after(book, "switch-page", G_CALLBACK(load_tab), NULL);
}

void pulse_shutdown(void) {
    pulse_state_close(db);
    g_queue_clear_full(&closed, g_free);
    g_clear_object(&context);
}

static GtkWidget *pack(GtkWidget *row, GtkWidget *widget, gboolean expand) {
    gtk_box_pack_start(GTK_BOX(row), widget, expand, TRUE, 0);
    return widget;
}

static GtkWidget *button(GtkWidget *row, const char *label, const char *tip, GCallback cb) {
    GtkWidget *b = pack(row, gtk_button_new_with_label(label), FALSE);
    gtk_widget_set_tooltip_text(b, tip);
    g_signal_connect(b, "clicked", cb, NULL);
    return b;
}

static void open_bookmark(GtkWidget *item) {
    const char *url = get(item, "url");
    if (url) pulse_open_page(book, current(), url);
}

void pulse_update_star(GtkWidget *page) {
    GtkWidget *star = get(page, "star");
    const char *url = address(page);
    GHashTable *urls = get(page, "bookmarks");
    gboolean saved = url && urls && g_hash_table_contains(urls, url);
    gtk_button_set_label(GTK_BUTTON(star), saved ? "★" : "☆");
    gtk_widget_set_sensitive(star, url && !private_mode);
}

static void bookmark_row(void *target, const char *url, const char *title, int unused) {
    GtkWidget *page = target;
    if (!g_utf8_validate(url, -1, NULL)) return;
    const char *label = *title && g_utf8_validate(title, -1, NULL) ? title : url;
    GHashTable *urls = get(page, "bookmarks");
    g_hash_table_add(urls, g_strdup(url));
    GtkWidget *item;
    if (g_hash_table_size(urls) <= 3) {
        item = button(get(page, "links"), label, url, G_CALLBACK(open_bookmark));
        GtkLabel *text = GTK_LABEL(gtk_bin_get_child(GTK_BIN(item)));
        gtk_label_set_max_width_chars(text, 16);
        gtk_label_set_ellipsize(text, PANGO_ELLIPSIZE_END);
    } else {
        GtkWidget *menu = get(page, "extra");
        item = gtk_menu_item_new_with_label(label);
        gtk_widget_set_tooltip_text(item, url);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
        g_signal_connect(item, "activate", G_CALLBACK(open_bookmark), NULL);
    }
    g_object_set_data_full(G_OBJECT(item), "url", g_strdup(url), g_free);
}

static void remove_child(GtkWidget *widget, gpointer unused) { gtk_widget_destroy(widget); }

static void refresh_links(GtkWidget *page) {
    GtkWidget *links = get(page, "links"), *extra = get(page, "extra");
    gtk_container_foreach(GTK_CONTAINER(links), remove_child, NULL);
    gtk_container_foreach(GTK_CONTAINER(extra), remove_child, NULL);
    GHashTable *urls = get(page, "bookmarks");
    g_hash_table_remove_all(urls);
    pulse_bookmarks(db, bookmark_row, page);
    gtk_widget_show_all(links);
    gtk_widget_show_all(extra);
    gtk_widget_set_visible(get(page, "more"), g_hash_table_size(urls) > 3);
    pulse_update_star(page);
}

static void toggle_bookmark(void) {
    GtkWidget *page = current();
    const char *url = address(page);
    if (private_mode || !url) return;
    const char *title = webkit_web_view_get_title(get(page, "view"));
    if (!pulse_toggle_bookmark(db, url, title ? title : "")) {
        notice(window, "Could not save bookmarks.");
        return;
    }
    for (int i = 0; i < gtk_notebook_get_n_pages(book); ++i)
        refresh_links(gtk_notebook_get_nth_page(book, i));
}

static void settings(void) {
    if (private_mode) return;
    GtkWidget *dialog = gtk_dialog_new_with_buttons("Settings – Pulse", window, GTK_DIALOG_MODAL,
        "Cancel", GTK_RESPONSE_CANCEL, "Save", GTK_RESPONSE_OK, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 460, -1);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    gtk_box_set_spacing(GTK_BOX(box), 9);
    gtk_container_set_border_width(GTK_CONTAINER(box), 16);
    pack(box, gtk_label_new("Search engine"), FALSE);
    GtkWidget *engine = pack(box, gtk_combo_box_text_new(), FALSE);
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(engine), "Brave Search");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(engine), "DuckDuckGo");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(engine), "Google");
    gtk_combo_box_set_active(GTK_COMBO_BOX(engine), prefs.engine);
    pack(box, gtk_label_new("Home and new tabs (https://… or blank)"), FALSE);
    GtkEntry *homepage = GTK_ENTRY(pack(box, gtk_entry_new(), FALSE));
    gtk_entry_set_text(homepage, prefs.home);
    pack(box, gtk_label_new("Download folder (blank for system default)"), FALSE);
    GtkEntry *folder = GTK_ENTRY(pack(box, gtk_entry_new(), FALSE));
    gtk_entry_set_text(folder, prefs.folder);
    GtkWidget *restore = pack(box, gtk_check_button_new_with_label("Restore open tabs at startup"), FALSE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(restore), prefs.restore);
    GtkWidget *left = pack(box, gtk_check_button_new_with_mnemonic("Show tabs in the _left sidebar"), FALSE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(left), prefs.tabs_left);
    GtkWidget *game = pack(box, gtk_check_button_new_with_mnemonic("Reduce _GPU load in Grand šverc (80% render scale)"), FALSE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(game), prefs.game_performance);
    pack(box, gtk_label_new("Reload the game to apply. Uncheck for full resolution."), FALSE);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_OK);
    gtk_widget_show_all(dialog);
    while (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
        PulsePrefs next = {0};
        next.engine = gtk_combo_box_get_active(GTK_COMBO_BOX(engine));
        next.restore = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(restore));
        next.tabs_left = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(left));
        next.game_performance = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(game));
        if (g_strlcpy(next.home, gtk_entry_get_text(homepage), sizeof(next.home)) >= sizeof(next.home) ||
                (*next.home && !pulse_valid_url(next.home))) {
            notice(GTK_WINDOW(dialog), "Enter an HTTP or HTTPS address without credentials.");
            continue;
        }
        if (g_strlcpy(next.folder, gtk_entry_get_text(folder), sizeof(next.folder)) >= sizeof(next.folder) ||
                (*next.folder && (!g_path_is_absolute(next.folder) || !g_file_test(next.folder, G_FILE_TEST_IS_DIR)))) {
            notice(GTK_WINDOW(dialog), "Enter the full path of an existing folder.");
            continue;
        }
        if (!pulse_set_prefs(db, &next)) {
            notice(GTK_WINDOW(dialog), "Could not save settings.");
            continue;
        }
        gboolean game_changed = prefs.game_performance != next.game_performance;
        prefs = next;
        if (game_changed) {
            for (int i = 0; i < gtk_notebook_get_n_pages(book); ++i) {
                WebKitWebView *view = get(gtk_notebook_get_nth_page(book, i), "view");
                if (view) configure_game_scale(view);
            }
        }
        position_tabs();
        break;
    }
    gtk_widget_destroy(dialog);
}

static WebKitFindController *finder(void) {
    WebKitWebView *view = get(current(), "view");
    return view ? webkit_web_view_get_find_controller(view) : NULL;
}

static void no_match(WebKitFindController *find, GtkLabel *status) {
    gtk_label_set_text(status, "No matches");
}

static void matches(WebKitFindController *find, guint count, GtkLabel *status) {
    char *label = g_strdup_printf("%u %s", count, count == 1 ? "match" : "matches");
    gtk_label_set_text(status, label);
    g_free(label);
}

static void search(GtkEntry *entry) {
    WebKitFindController *find = finder();
    if (!find) return;
    gtk_label_set_text(get(current(), "matches"), "");
    const char *query = gtk_entry_get_text(entry);
    if (*query)
        webkit_find_controller_search(find, query, WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE |
                                      WEBKIT_FIND_OPTIONS_WRAP_AROUND, G_MAXUINT);
    else webkit_find_controller_search_finish(find);
}

static void find_page(void) {
    GtkWidget *page = current();
    if (!finder() || get(page, "home")) return;
    if (!get(page, "find-signals")) {
        GtkLabel *status = get(page, "matches");
        g_signal_connect_object(finder(), "failed-to-find-text", G_CALLBACK(no_match), status, 0);
        g_signal_connect_object(finder(), "found-text", G_CALLBACK(matches), status, 0);
        g_object_set_data(G_OBJECT(page), "find-signals", GINT_TO_POINTER(1));
    }
    GtkWidget *entry = get(page, "query");
    gtk_widget_show(get(page, "find"));
    gtk_widget_grab_focus(entry);
    gtk_editable_select_region(GTK_EDITABLE(entry), 0, -1);
    search(GTK_ENTRY(entry));
}

static void next_match(void) {
    if (finder()) webkit_find_controller_search_next(finder());
}

static void previous_match(void) {
    if (finder()) webkit_find_controller_search_previous(finder());
}

static void close_find(void) {
    if (finder()) webkit_find_controller_search_finish(finder());
    gtk_widget_hide(get(current(), "find"));
    gtk_widget_grab_focus(get(current(), "view"));
}

static void menu_item(GtkWidget *menu, const char *label, GCallback cb) {
    GtkWidget *item = gtk_menu_item_new_with_label(label);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    g_signal_connect(item, "activate", cb, NULL);
}

static void downloads(void) { pulse_downloads(window); }
static void network(void) { pulse_network(window, book); }

static gboolean draw_tool_icon(GtkWidget *area, cairo_t *cr, gpointer download) {
    GdkRGBA color;
    GtkWidget *button = gtk_widget_get_parent(area);
    gtk_style_context_get_color(gtk_widget_get_style_context(button), gtk_widget_get_state_flags(button), &color);
    gdk_cairo_set_source_rgba(cr, &color);
    cairo_translate(cr, gtk_widget_get_allocated_width(area) / 2, gtk_widget_get_allocated_height(area) / 2);
    cairo_set_line_width(cr, 1.8);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    if (download) {
        cairo_move_to(cr, 0, -9); cairo_line_to(cr, 0, 3);
        cairo_move_to(cr, -5, -2); cairo_line_to(cr, 0, 3); cairo_line_to(cr, 5, -2);
        cairo_move_to(cr, -9, 3); cairo_line_to(cr, -9, 8);
        cairo_line_to(cr, 9, 8); cairo_line_to(cr, 9, 3);
    } else {
        cairo_move_to(cr, -10, 1); cairo_line_to(cr, -6, 1); cairo_line_to(cr, -3, -9);
        cairo_line_to(cr, 2, 9); cairo_line_to(cr, 5, -1); cairo_line_to(cr, 10, -1);
    }
    cairo_stroke(cr);
    return TRUE;
}

void pulse_toolbar_icons(GtkWidget *bar) {
    for (int i = 0; i < 2; ++i) {
        GtkWidget *tool = pack(bar, gtk_button_new(), FALSE);
        GtkWidget *icon = gtk_drawing_area_new();
        gtk_widget_set_size_request(icon, 22, 22);
        gtk_container_add(GTK_CONTAINER(tool), icon);
        gtk_widget_set_tooltip_text(tool, i ? "Downloads (Ctrl+J)" : "Network (Ctrl+Shift+E)");
        atk_object_set_name(gtk_widget_get_accessible(tool), i ? "Downloads" : "Network");
        g_signal_connect(icon, "draw", G_CALLBACK(draw_tool_icon), GINT_TO_POINTER(i));
        g_signal_connect(tool, "clicked", i ? G_CALLBACK(downloads) : G_CALLBACK(network), NULL);
    }
}

void pulse_toolbar(GtkWidget *page, GtkWidget *bar) {
    GtkWidget *tools = pack(bar, gtk_menu_button_new(), FALSE);
    gtk_button_set_label(GTK_BUTTON(tools), "···");
    gtk_widget_set_tooltip_text(tools, "Pulse menu");
    GtkWidget *menu = gtk_menu_new();
    menu_item(menu, "New private window    Ctrl+Shift+N", G_CALLBACK(private_window));
    menu_item(menu, "Reopen closed tab    Ctrl+Shift+T", G_CALLBACK(reopen));
    menu_item(menu, "Find on page    Ctrl+F", G_CALLBACK(find_page));
    menu_item(menu, "Downloads    Ctrl+J", G_CALLBACK(downloads));
    menu_item(menu, "Network    Ctrl+Shift+E", G_CALLBACK(network));
    menu_item(menu, "Clear cookies and cache…    Ctrl+Shift+Del", G_CALLBACK(clear_data));
    if (!private_mode) menu_item(menu, "Settings…    Ctrl+,", G_CALLBACK(settings));
    gtk_widget_show_all(menu);
    gtk_menu_button_set_popup(GTK_MENU_BUTTON(tools), menu);

    GtkWidget *row = pack(page, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4), FALSE);
    gtk_widget_set_name(row, "links");
    button(row, "Home", "Home (Alt+Home)", G_CALLBACK(home));
    GtkWidget *star = button(row, "☆", "Toggle bookmark (Ctrl+D)", G_CALLBACK(toggle_bookmark));
    g_object_set_data(G_OBJECT(page), "star", star);
    g_object_set_data(G_OBJECT(page), "links", pack(row, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4), FALSE));
    GtkWidget *more = pack(row, gtk_menu_button_new(), FALSE);
    gtk_button_set_label(GTK_BUTTON(more), "»");
    gtk_widget_set_no_show_all(more, TRUE);
    GtkWidget *extra = gtk_menu_new();
    gtk_menu_button_set_popup(GTK_MENU_BUTTON(more), extra);
    g_object_set_data(G_OBJECT(page), "more", more);
    g_object_set_data(G_OBJECT(page), "extra", extra);
    g_object_set_data_full(G_OBJECT(page), "bookmarks", g_hash_table_new_full(g_str_hash, g_str_equal,
                             g_free, NULL), (GDestroyNotify)g_hash_table_unref);
    refresh_links(page);
    pack(row, gtk_label_new(private_mode ? "Private" : ""), TRUE);

    GtkWidget *find = pack(page, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5), FALSE);
    gtk_widget_set_name(find, "find");
    GtkWidget *query = pack(find, gtk_entry_new(), TRUE);
    g_object_set_data(G_OBJECT(page), "matches", pack(find, gtk_label_new(""), FALSE));
    gtk_entry_set_placeholder_text(GTK_ENTRY(query), "Find on page");
    g_signal_connect(query, "changed", G_CALLBACK(search), NULL);
    g_signal_connect(query, "activate", G_CALLBACK(next_match), NULL);
    button(find, "↑", "Previous", G_CALLBACK(previous_match));
    button(find, "↓", "Next", G_CALLBACK(next_match));
    button(find, "×", "Close (Esc)", G_CALLBACK(close_find));
    g_object_set_data(G_OBJECT(page), "find", find);
    g_object_set_data(G_OBJECT(page), "query", query);
    gtk_widget_show_all(find);
    gtk_widget_hide(find);
    gtk_widget_set_no_show_all(find, TRUE);
}

int pulse_tool_key(guint key, guint mods) {
    key = gdk_keyval_to_lower(key);
    gboolean shift = (mods & GDK_SHIFT_MASK) != 0;
    if (mods & GDK_CONTROL_MASK) {
        if (shift && key == GDK_KEY_t) reopen();
        else if (shift && key == GDK_KEY_n) private_window();
        else if (shift && key == GDK_KEY_e) network();
        else if (shift && key == GDK_KEY_Delete) clear_data();
        else if (key == GDK_KEY_F5) hard_reload();
        else if (key == GDK_KEY_d) toggle_bookmark();
        else if (key == GDK_KEY_j) downloads();
        else if (key == GDK_KEY_f) find_page();
        else if (key == GDK_KEY_comma) settings();
        else return 0;
    } else if ((mods & GDK_MOD1_MASK) && key == GDK_KEY_Home) home();
    else if (gtk_widget_get_visible(get(current(), "find"))) {
        if (key == GDK_KEY_Escape) close_find();
        else if (shift && key == GDK_KEY_Return) previous_match();
        else return 0;
    } else return 0;
    return 1;
}
