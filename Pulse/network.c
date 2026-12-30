#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <string.h>
#include "network.h"

/* Each Pulse process owns a single notebook and at most one Network window. */
static GtkNotebook *book;
static GtkWidget *dialog, *summary;
static GtkListStore *rows;
static WebKitWebResource *source;
static GCancellable *pending;
static gchar *previous;
static guint timer;

/* WebKitGTK can expose timings without responseStatus. Keep only the displayed
 * name and HTTP code in request order, scoped to the main resource's lifetime. */
typedef struct { gchar *name; guint code; } Status;

static void free_status(gpointer entry) { g_free(((Status *)entry)->name); }

static guint http_code(WebKitWebResource *resource) {
    WebKitURIResponse *response = webkit_web_resource_get_response(resource);
    return response ? webkit_uri_response_get_status_code(response) : 0;
}

static void response_ready(WebKitWebResource *resource, GParamSpec *prop, WebKitWebResource *main) {
    GArray *codes = g_object_get_data(G_OBJECT(main), "network-codes");
    guint index = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(resource), "network-index"));
    g_array_index(codes, Status, index).code = http_code(resource);
    if (source == main) g_clear_pointer(&previous, g_free);
}

void pulse_network_started(WebKitWebView *view, WebKitWebResource *resource, WebKitURIRequest *request, gpointer data) {
    WebKitWebResource *main = webkit_web_view_get_main_resource(view);
    if (!main || main == resource) return;
    const char *uri = webkit_uri_request_get_uri(request);
    if (!uri || (!g_str_has_prefix(uri, "https://") && !g_str_has_prefix(uri, "http://"))) return;
    GArray *codes = g_object_get_data(G_OBJECT(main), "network-codes");
    if (!codes) {
        codes = g_array_new(FALSE, FALSE, sizeof(Status));
        g_array_set_clear_func(codes, free_status);
        g_object_set_data_full(G_OBJECT(main), "network-codes", codes, (GDestroyNotify)g_array_unref);
    }
    if (codes->len >= 250) return;
    const char *name = strstr(uri, "://") + 3;
    const char *at = g_strrstr_len(name, strcspn(name, "/?#"), "@");
    if (at) name = at + 1;
    Status item = {g_strndup(name, MIN(strcspn(name, "?#"), 512)), http_code(resource)};
    g_object_set_data(G_OBJECT(resource), "network-index", GUINT_TO_POINTER(codes->len));
    g_array_append_val(codes, item);
    g_signal_connect_object(resource, "notify::response", G_CALLBACK(response_ready), main, 0);
}

static WebKitWebView *selected_view(void) {
    GtkWidget *page = gtk_notebook_get_nth_page(book, gtk_notebook_get_current_page(book));
    if (!page || g_object_get_data(G_OBJECT(page), "home")) return NULL;
    return g_object_get_data(G_OBJECT(page), "view");
}

static void display(const char *text) {
    if (!g_strcmp0(previous, text)) return;
    g_free(previous);
    previous = g_strdup(text);
    gchar **lines = g_strsplit(text, "\n", 253);
    gtk_label_set_text(GTK_LABEL(summary), lines[0]);
    GArray *codes = source ? g_object_get_data(G_OBJECT(source), "network-codes") : NULL;
    gboolean used[250] = {FALSE};
    GtkTreeIter iter;
    gboolean valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(rows), &iter);
    for (int i = 1; i <= 251 && lines[i]; ++i) {
        gchar **fields = g_strsplit(lines[i], "\t", 4);
        if (g_strv_length(fields) == 4) {
            guint status = i == 1 && source ? http_code(source) : 0;
            if (i > 1 && codes) {
                for (guint j = 0; j < codes->len; ++j) {
                    Status *entry = &g_array_index(codes, Status, j);
                    if (used[j] || strcmp(entry->name, fields[0])) continue;
                    used[j] = TRUE;
                    status = entry->code;
                    break;
                }
            }
            gchar code[12];
            g_snprintf(code, sizeof(code), "%u", status);
            if (!valid) gtk_list_store_append(rows, &iter);
            gtk_list_store_set(rows, &iter, 0, fields[0], 1, status && !strcmp(fields[1], "—") ? code : fields[1],
                               2, fields[2], 3, fields[3], -1);
            valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(rows), &iter);
        }
        g_strfreev(fields);
    }
    while (valid) valid = gtk_list_store_remove(rows, &iter);
    g_strfreev(lines);
}

static void received(GObject *object, GAsyncResult *result, gpointer token) {
    WebKitWebView *view = WEBKIT_WEB_VIEW(object);
    JSCValue *value = webkit_web_view_evaluate_javascript_finish(view, result, NULL);
    if (pending == token) {
        g_clear_object(&pending);
        if (dialog && selected_view() == view && webkit_web_view_get_main_resource(view) == source) {
            gchar *text = value && jsc_value_is_string(value) ? jsc_value_to_string(value) : NULL;
            display(text && *text && strlen(text) <= 150000 ? text : "Network information unavailable.");
            g_free(text);
        }
    }
    g_clear_object(&value);
    g_object_unref(token);
}

static void cancel_read(void) {
    if (pending) g_cancellable_cancel(pending);
    g_clear_object(&pending);
}

static gboolean refresh(gpointer data) {
    WebKitWebView *view = selected_view();
    WebKitWebResource *resource = view ? webkit_web_view_get_main_resource(view) : NULL;
    if (source != resource) {
        cancel_read();
        g_set_object(&source, resource);
        display("Reading requests…");
    }
    if (!source) display(view ? "Reading requests…" : "Open a web page to see requests.");
    else if (!pending) {
        pending = g_cancellable_new();
        webkit_web_view_evaluate_javascript(view, pulse_network_script, -1, "pulse-network", NULL,
                                             pending, received, g_object_ref(pending));
    }
    return G_SOURCE_CONTINUE;
}

static void closed(GtkWidget *widget, gpointer data) {
    g_source_remove(timer);
    dialog = NULL;
    cancel_read();
    g_clear_object(&source);
    g_clear_pointer(&previous, g_free);
}

void pulse_network(GtkWindow *owner, GtkNotebook *tabs) {
    if (dialog) {
        gtk_window_present(GTK_WINDOW(dialog));
        return;
    }
    book = tabs;
    dialog = gtk_dialog_new_with_buttons("Network – Pulse", owner, GTK_DIALOG_DESTROY_WITH_PARENT,
                                         "Close", GTK_RESPONSE_CLOSE, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 800, 430);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    gtk_box_set_spacing(GTK_BOX(box), 10);
    summary = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(summary), 0);
    gtk_box_pack_start(GTK_BOX(box), summary, FALSE, FALSE, 0);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
    rows = gtk_list_store_new(4, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
    GtkWidget *list = gtk_tree_view_new_with_model(GTK_TREE_MODEL(rows));
    g_object_unref(rows);
    gtk_container_add(GTK_CONTAINER(scroll), list);
    const char *names[] = {"Request", "HTTP", "Size", "Time"};
    for (int i = 0; i < 4; ++i) {
        GtkCellRenderer *cell = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *col = gtk_tree_view_column_new_with_attributes(names[i], cell, "text", i, NULL);
        if (i == 0) {
            g_object_set(cell, "ellipsize", PANGO_ELLIPSIZE_MIDDLE, NULL);
            gtk_tree_view_column_set_expand(col, TRUE);
        } else {
            gtk_tree_view_column_set_min_width(col, i == 1 ? 70 : 100);
            gtk_tree_view_column_set_alignment(col, 1);
            g_object_set(cell, "xalign", 1.0f, NULL);
        }
        gtk_tree_view_append_column(GTK_TREE_VIEW(list), col);
    }
    g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_widget_destroy), dialog);
    g_signal_connect(dialog, "destroy", G_CALLBACK(closed), NULL);
    gtk_widget_show_all(dialog);
    timer = g_timeout_add(1000, refresh, NULL);
    refresh(NULL);
}
