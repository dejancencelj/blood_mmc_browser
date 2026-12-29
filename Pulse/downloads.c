#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include "state.h"

static GtkWidget *dialog, *list, *empty;

static gboolean dismiss(GtkWidget *widget, GdkEventKey *event, gpointer unused) {
    if (event->keyval != GDK_KEY_Escape) return FALSE;
    gtk_widget_hide(widget);
    return TRUE;
}

static void create_dialog(GtkWindow *owner) {
    if (dialog) return;
    dialog = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(dialog), "Downloads – Pulse");
    gtk_window_set_transient_for(GTK_WINDOW(dialog), owner);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 540, 300);
    g_signal_connect(dialog, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), NULL);
    g_signal_connect(dialog, "key-press-event", G_CALLBACK(dismiss), NULL);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(dialog), scroll);
    list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(list), 16);
    gtk_container_add(GTK_CONTAINER(scroll), list);
    empty = gtk_label_new("No downloads this session");
    gtk_container_add(GTK_CONTAINER(list), empty);
    gtk_widget_show_all(scroll);
}

void pulse_downloads(GtkWindow *owner) {
    create_dialog(owner);
    gtk_window_present(GTK_WINDOW(dialog));
}

static gboolean destination(WebKitDownload *download, const char *suggestion, PulsePrefs *prefs) {
    const char *dir = *prefs->folder ? prefs->folder : g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (!dir) dir = g_get_home_dir();
    if (!g_path_is_absolute(dir) || g_mkdir_with_parents(dir, 0700) != 0) {
        webkit_download_cancel(download);
        return TRUE;
    }
    char *name = g_path_get_basename(suggestion && *suggestion ? suggestion : "download");
    if (name[0] == '.' || name[0] == '/') {
        char *safe = g_strconcat("download-", name, NULL);
        g_free(name);
        name = safe;
    }
    char *path = g_build_filename(dir, name, NULL);
    for (int i = 1; i < 1000 && g_file_test(path, G_FILE_TEST_EXISTS); ++i) {
        g_free(path);
        path = g_strdup_printf("%s/%d-%s", dir, i, name);
    }
    char *uri = g_filename_to_uri(path, NULL, NULL);
    webkit_download_set_allow_overwrite(download, FALSE);
    if (uri) webkit_download_set_destination(download, uri);
    else webkit_download_cancel(download);
    g_free(uri);
    g_free(path);
    g_free(name);
    return TRUE;
}

static void progress(WebKitDownload *download, GParamSpec *spec, GtkWidget *bar) {
    if (g_object_get_data(G_OBJECT(download), "done")) return;
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar), webkit_download_get_estimated_progress(download));
    char *size = g_format_size(webkit_download_get_received_data_length(download));
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(bar), size);
    g_free(size);
}

static void created(WebKitDownload *download, const char *uri, GtkWidget *label) {
    char *path = g_filename_from_uri(uri, NULL, NULL);
    if (!path) return;
    char *name = g_filename_display_basename(path);
    gtk_label_set_text(GTK_LABEL(label), name);
    gtk_widget_set_tooltip_text(label, path);
    g_free(name);
    g_free(path);
}

static void failed(WebKitDownload *download, GError *error, GtkWidget *bar) {
    g_object_set_data(G_OBJECT(download), "failed", GINT_TO_POINTER(1));
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(bar),
        g_error_matches(error, WEBKIT_DOWNLOAD_ERROR, WEBKIT_DOWNLOAD_ERROR_CANCELLED_BY_USER) ?
        "Cancelled" : "Failed");
    gtk_widget_set_tooltip_text(bar, error->message);
}

static void finished(WebKitDownload *download, GtkButton *button) {
    g_object_set_data(G_OBJECT(download), "done", GINT_TO_POINTER(1));
    if (g_object_get_data(G_OBJECT(download), "failed")) {
        gtk_widget_set_sensitive(GTK_WIDGET(button), FALSE);
        gtk_button_set_label(button, "Stopped");
        g_object_set_data(G_OBJECT(button), "download", NULL);
        return;
    }
    GtkProgressBar *bar = g_object_get_data(G_OBJECT(button), "bar");
    gtk_progress_bar_set_fraction(bar, 1.0);
    gtk_progress_bar_set_text(bar, "Complete");
    g_object_set_data_full(G_OBJECT(button), "file", g_strdup(webkit_download_get_destination(download)), g_free);
    gtk_button_set_label(button, "Open");
    g_object_set_data(G_OBJECT(button), "download", NULL);
}

static void activate(GtkWidget *button, gpointer unused) {
    const char *uri = g_object_get_data(G_OBJECT(button), "file");
    if (!uri) {
        WebKitDownload *download = g_object_get_data(G_OBJECT(button), "download");
        if (download) webkit_download_cancel(download);
        return;
    }
    GError *error = NULL;
    if (!gtk_show_uri_on_window(GTK_WINDOW(dialog), uri, GDK_CURRENT_TIME, &error)) {
        GtkWidget *message = gtk_message_dialog_new(GTK_WINDOW(dialog), GTK_DIALOG_MODAL,
            GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", error->message);
        gtk_dialog_run(GTK_DIALOG(message));
        gtk_widget_destroy(message);
        g_error_free(error);
    }
}

void pulse_download_started(WebKitWebContext *context, WebKitDownload *download, PulsePrefs *prefs) {
    WebKitWebView *view = webkit_download_get_web_view(download);
    if (!view) return;
    pulse_downloads(GTK_WINDOW(gtk_widget_get_toplevel(GTK_WIDGET(view))));
    gtk_widget_hide(empty);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *label = gtk_label_new("Starting download…");
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    GtkWidget *bar = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(bar), TRUE);
    GtkWidget *action = gtk_button_new_with_label("Cancel");
    gtk_container_add(GTK_CONTAINER(text), label);
    gtk_container_add(GTK_CONTAINER(text), bar);
    gtk_box_pack_start(GTK_BOX(row), text, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(row), action);
    gtk_box_pack_start(GTK_BOX(list), row, FALSE, TRUE, 0);
    gtk_box_reorder_child(GTK_BOX(list), row, 0);
    g_object_set_data(G_OBJECT(action), "bar", bar);
    g_object_set_data_full(G_OBJECT(action), "download", g_object_ref(download), g_object_unref);
    g_signal_connect(action, "clicked", G_CALLBACK(activate), NULL);
    g_signal_connect(download, "decide-destination", G_CALLBACK(destination), prefs);
    g_signal_connect_object(download, "created-destination", G_CALLBACK(created), label, 0);
    g_signal_connect_object(download, "notify::estimated-progress", G_CALLBACK(progress), bar, 0);
    g_signal_connect_object(download, "failed", G_CALLBACK(failed), bar, 0);
    g_signal_connect_object(download, "finished", G_CALLBACK(finished), action, 0);
    gtk_widget_show_all(row);
}
