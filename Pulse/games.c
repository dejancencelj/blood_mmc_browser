#include <gtk/gtk.h>
#include "games.h"

extern void pulse_open_page(GtkNotebook *book, GtkWidget *page, const char *url);

static void open_game(GtkWidget *button, gpointer data) {
    GtkWidget *page = data;
    const PulseGame *game = g_object_get_data(G_OBJECT(button), "game");
    pulse_open_page(GTK_NOTEBOOK(gtk_widget_get_parent(page)), page, game->url);
}

static GtkWidget *label(GtkWidget *box, const char *name, const char *text, float align) {
    GtkWidget *widget = gtk_label_new(text);
    gtk_widget_set_name(widget, name);
    gtk_label_set_xalign(GTK_LABEL(widget), align);
    gtk_box_pack_start(GTK_BOX(box), widget, FALSE, TRUE, 0);
    return widget;
}

static gboolean draw_cover(GtkWidget *widget, cairo_t *cr, gpointer data) {
    const PulseGame *game = data;
    static GdkPixbuf *covers[pulse_game_count];
    GdkPixbuf **cover = &covers[game - pulse_games];
    if (!*cover) {
        GInputStream *stream = g_memory_input_stream_new_from_data(game->cover, game->bytes, NULL);
        *cover = gdk_pixbuf_new_from_stream(stream, NULL, NULL);
        g_object_unref(stream);
    }
    if (!*cover) return FALSE;
    int w = gtk_widget_get_allocated_width(widget), h = gtk_widget_get_allocated_height(widget);
    cairo_arc(cr, 13, 13, 13, G_PI, 1.5*G_PI);
    cairo_arc(cr, w-13, 13, 13, 1.5*G_PI, 2*G_PI);
    cairo_line_to(cr, w, h);
    cairo_line_to(cr, 0, h);
    cairo_clip(cr);
    cairo_scale(cr, (double)w / gdk_pixbuf_get_width(*cover), (double)h / gdk_pixbuf_get_height(*cover));
    gdk_cairo_set_source_pixbuf(cr, *cover, 0, 0);
    cairo_paint(cr);
    return TRUE;
}

static GtkWidget *game_button(GtkWidget *page, const PulseGame *game) {
    GtkWidget *button = gtk_button_new();
    gtk_widget_set_name(button, "game");
    gtk_widget_set_tooltip_text(button, game->url);
    atk_object_set_name(gtk_widget_get_accessible(button), game->title);
    g_object_set_data(G_OBJECT(button), "game", (gpointer)game);
    g_signal_connect(button, "clicked", G_CALLBACK(open_game), page);
    GtkWidget *tile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(button), tile);
    GtkWidget *image = gtk_drawing_area_new();
    gtk_widget_set_size_request(image, 352, 198);
    g_signal_connect(image, "draw", G_CALLBACK(draw_cover), (gpointer)game);
    gtk_box_pack_start(GTK_BOX(tile), image, FALSE, TRUE, 0);
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(bar), 13);
    gtk_box_pack_start(GTK_BOX(tile), bar, FALSE, TRUE, 0);
    GtkWidget *details = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_box_pack_start(GTK_BOX(bar), details, TRUE, TRUE, 0);
    label(details, "game-title", game->title, 0);
    GUri *url = g_uri_parse(game->url, G_URI_FLAGS_NONE, NULL);
    label(details, "game-site", url ? g_uri_get_host(url) : game->url, 0);
    if (url) g_uri_unref(url);
    GtkWidget *play = label(bar, "game-play", "▶", 0.5);
    gtk_widget_set_valign(play, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(play, 34, 34);
    return button;
}

GtkWidget *pulse_game_grid(GtkWidget *page) {
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_name(scroll, "home");
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_valign(content, GTK_ALIGN_CENTER);
    gtk_container_set_border_width(GTK_CONTAINER(content), 14);
    gtk_container_add(GTK_CONTAINER(scroll), content);
    label(content, "logo", "∿  Pulse", 0.5);
    label(content, "version", PULSE_VERSION_LABEL, 0.5);
    GtkWidget *games = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_halign(games, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(content), games, FALSE, TRUE, 0);
    label(games, "games-heading", "Games", 0);
    GtkWidget *flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 1);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 3);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 14);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 14);
    gtk_box_pack_start(GTK_BOX(games), flow, FALSE, TRUE, 0);
    for (int i = 0; i < pulse_game_count; ++i)
        gtk_flow_box_insert(GTK_FLOW_BOX(flow), game_button(page, &pulse_games[i]), -1);
    GtkWidget *hints = label(content, "game-hints", "Ctrl + L   Address      ·      Ctrl + T   New tab      ·      Ctrl + H   History", 0.5);
    gtk_label_set_line_wrap(GTK_LABEL(hints), TRUE);
    return scroll;
}
