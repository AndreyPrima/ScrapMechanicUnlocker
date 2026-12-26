#include "view_gtk.h"
#include "catalog.h"
#include "service.h"

#include <cairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    GtkWidget *window;
    GtkWidget *count_label;
    GtkWidget *detail_label;
    GtkWidget *category_combo;
    GtkWidget *state_combo;
    GtkWidget *search_entry;
    GtkWidget *flow;

    sm_outfit_catalog cat;
    char **folded_titles; /* g_utf8_casefold() cache aligned with cat.items */
    bool *owned;          /* aligned with cat.items; valid when has_unlock */
    bool has_unlock;
    size_t owned_count;

    GtkWidget **children;      /* flow box children aligned with cat.items */
    GtkWidget **images;        /* image widgets aligned with cat.items */
    GtkWidget **status_labels; /* status labels aligned with cat.items */

    GdkPixbuf *atlas_pixbuf;
    GdkPixbuf *placeholder;
} gtk_viewer;

static void free_atlas_pixels(guchar *pixels, gpointer data) {
    (void)data;
    free(pixels);
}

static GdkPixbuf *make_placeholder(int size) {
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    if (!surface) return nullptr;
    cairo_t *cr = cairo_create(surface);
    if (!cr) {
        cairo_surface_destroy(surface);
        return nullptr;
    }
    cairo_set_source_rgba(cr, 0.5, 0.5, 0.5, 0.16);
    cairo_rectangle(cr, 0, 0, size, size);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 0.5, 0.5, 0.5, 0.45);
    cairo_set_line_width(cr, 2.0);
    cairo_rectangle(cr, 1, 1, size - 2, size - 2);
    cairo_stroke(cr);
    cairo_set_source_rgba(cr, 0.5, 0.5, 0.5, 0.9);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, size * 0.36);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, "?", &ext);
    cairo_move_to(cr, (size - ext.width) / 2.0 - ext.x_bearing,
                  (size - ext.height) / 2.0 - ext.y_bearing);
    cairo_show_text(cr, "?");
    cairo_destroy(cr);
    GdkPixbuf *pb = gdk_pixbuf_get_from_surface(surface, 0, 0, size, size);
    cairo_surface_destroy(surface);
    return pb;
}

static void apply_filter(gtk_viewer *v) {
    if (!v || !v->children) return;

    int active_cat = gtk_combo_box_get_active(GTK_COMBO_BOX(v->category_combo));
    int active_state = gtk_combo_box_get_active(GTK_COMBO_BOX(v->state_combo));
    const char *query = gtk_entry_get_text(GTK_ENTRY(v->search_entry));
    char *folded_query = (query && query[0] != '\0') ? g_utf8_casefold(query, -1) : nullptr;

    size_t shown = 0;
    for (size_t i = 0; i < v->cat.count; i++) {
        const sm_catalog_item *item = &v->cat.items[i];
        bool match = true;
        if (active_cat > 0 && (int)item->category != active_cat - 1) match = false;
        if (match && v->has_unlock && v->owned) {
            if (active_state == 1 && v->owned[i]) match = false;
            if (active_state == 2 && !v->owned[i]) match = false;
        }
        if (match && folded_query) {
            const char *hay = (v->folded_titles && v->folded_titles[i])
                                  ? v->folded_titles[i]
                                  : "";
            if (strstr(hay, folded_query) == nullptr) match = false;
        }
        gtk_widget_set_visible(v->children[i], match);
        if (match) shown++;
    }
    g_free(folded_query);

    char count[160];
    if (v->cat.count == 0) {
        snprintf(count, sizeof(count), "No items loaded.");
    } else {
        snprintf(count, sizeof(count), "Showing %zu of %zu items", shown, v->cat.count);
    }
    gtk_label_set_text(GTK_LABEL(v->count_label), count);
}

static void on_filter_changed(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    apply_filter((gtk_viewer *)user_data);
}

static void on_viewer_destroy(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    gtk_viewer *v = (gtk_viewer *)user_data;
    if (!v) return;

    if (v->images) {
        for (size_t i = 0; i < v->cat.count; i++) {
            if (v->images[i]) gtk_image_clear(GTK_IMAGE(v->images[i]));
        }
    }
    if (v->folded_titles) {
        for (size_t i = 0; i < v->cat.count; i++) g_free(v->folded_titles[i]);
        g_free(v->folded_titles);
    }
    g_clear_object(&v->atlas_pixbuf);
    g_clear_object(&v->placeholder);
    sm_catalog_free(&v->cat);
    g_free(v->owned);
    g_free(v->children);
    g_free(v->images);
    g_free(v->status_labels);
    g_free(v);
}

void sm_view_gtk_set_unlock(GtkWidget *viewer, const sm_outfit_set *outfits,
                            const char *unlock_path) {
    if (!viewer) return;
    gtk_viewer *v = (gtk_viewer *)g_object_get_data(G_OBJECT(viewer), "sm-viewer-state");
    if (!v) return;

    g_free(v->owned);
    v->owned = nullptr;
    v->owned_count = 0;
    v->has_unlock = false;

    if (unlock_path && unlock_path[0] != '\0' && outfits && v->cat.count > 0) {
        bool *sorted = nullptr;
        size_t sorted_count = 0;
        if (sm_service_presence(unlock_path, outfits, &sorted, &sorted_count) == SM_OK &&
            sorted_count == sm_outfits_count(outfits)) {
            bool *mapped = g_new0(bool, v->cat.count);
            for (size_t i = 0; i < v->cat.count; i++) {
                size_t oi = v->cat.items[i].outfit_index;
                if (oi < sorted_count && sorted[oi]) {
                    mapped[i] = true;
                    v->owned_count++;
                }
            }
            v->owned = mapped;
            v->has_unlock = true;
        }
        free(sorted);
    }

    for (size_t i = 0; i < v->cat.count; i++) {
        const char *text = "";
        if (v->has_unlock && v->owned) {
            text = v->owned[i] ? "Already in unlock file" : "Will be added";
        }
        if (v->status_labels && v->status_labels[i]) {
            gtk_label_set_text(GTK_LABEL(v->status_labels[i]), text);
        }
    }

    if (v->state_combo) {
        gtk_widget_set_sensitive(v->state_combo, v->has_unlock ? TRUE : FALSE);
        gtk_combo_box_set_active(GTK_COMBO_BOX(v->state_combo), 0);
    }
    if (v->detail_label) {
        if (v->has_unlock) {
            char line[320];
            snprintf(line, sizeof(line), "%s %zu of %zu items are already in the unlock file.",
                     v->cat.detail, v->owned_count, v->cat.count);
            gtk_label_set_text(GTK_LABEL(v->detail_label), line);
        } else {
            gtk_label_set_text(GTK_LABEL(v->detail_label), v->cat.detail);
        }
    }
    apply_filter(v);
}

GtkWidget *sm_view_gtk_open(GtkWindow *parent, const sm_outfit_set *outfits,
                            const char *game_dir, const char *unlock_path) {
    gtk_viewer *v = g_new0(gtk_viewer, 1);
    sm_catalog_init(&v->cat);
    sm_catalog_build(&v->cat, outfits, game_dir);

    v->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(v->window), "Items you are unlocking");
    gtk_window_set_default_size(GTK_WINDOW(v->window), 920, 720);
    gtk_window_set_transient_for(GTK_WINDOW(v->window), parent);
    gtk_container_set_border_width(GTK_CONTAINER(v->window), 16);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_add(GTK_CONTAINER(v->window), root);

    GtkWidget *title = gtk_label_new(nullptr);
    gtk_label_set_markup(GTK_LABEL(title),
                         "<span size='x-large' weight='bold'>Items you are unlocking</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);

    v->count_label = gtk_label_new("Showing 0 items");
    gtk_style_context_add_class(gtk_widget_get_style_context(v->count_label), "dim-label");
    gtk_label_set_xalign(GTK_LABEL(v->count_label), 0.0f);

    v->detail_label = gtk_label_new(v->cat.detail);
    gtk_label_set_line_wrap(GTK_LABEL(v->detail_label), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(v->detail_label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_xalign(GTK_LABEL(v->detail_label), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(v->detail_label), "dim-label");

    /* Filter row */
    GtkWidget *filters = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    GtkWidget *cat_lbl = gtk_label_new("Category:");
    v->category_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(v->category_combo), "All categories");
    for (int c = 0; c < (int)SM_OUTFIT_CATEGORY_COUNT; c++) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(v->category_combo),
                                       sm_outfit_category_label((sm_outfit_category)c));
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(v->category_combo), 0);

    GtkWidget *state_lbl = gtk_label_new("Show:");
    v->state_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(v->state_combo), "All items");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(v->state_combo), "Will be added");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(v->state_combo), "Already in unlock file");
    gtk_combo_box_set_active(GTK_COMBO_BOX(v->state_combo), 0);
    gtk_widget_set_sensitive(v->state_combo, FALSE);

    v->search_entry = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(v->search_entry), "Search items…");
    gtk_widget_set_hexpand(v->search_entry, TRUE);

    gtk_box_pack_start(GTK_BOX(filters), cat_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(filters), v->category_combo, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(filters), state_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(filters), v->state_combo, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(filters), v->search_entry, TRUE, TRUE, 0);

    /* Scrollable gallery */
    GtkWidget *scrolled = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scrolled, TRUE);
    gtk_widget_set_hexpand(scrolled, TRUE);

    v->flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(v->flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(v->flow), TRUE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(v->flow), 20);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(v->flow), 1);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(v->flow), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(v->flow), 10);
    gtk_container_set_border_width(GTK_CONTAINER(v->flow), 4);
    gtk_container_add(GTK_CONTAINER(scrolled), v->flow);

    if (v->cat.count > 0) {
        v->folded_titles = g_new0(char *, v->cat.count);
        v->children = g_new0(GtkWidget *, v->cat.count);
        v->images = g_new0(GtkWidget *, v->cat.count);
        v->status_labels = g_new0(GtkWidget *, v->cat.count);
    }

    if (v->cat.has_icons && v->cat.atlas_rgba && v->cat.atlas_width > 0 && v->cat.atlas_height > 0) {
        /* Transfer atlas pixel ownership to GdkPixbuf so subpixbuf lifetimes are always safe. */
        int stride = (int)v->cat.atlas_width * 4;
        GdkPixbuf *pb = gdk_pixbuf_new_from_data(
            v->cat.atlas_rgba, GDK_COLORSPACE_RGB, TRUE, 8,
            (int)v->cat.atlas_width, (int)v->cat.atlas_height, stride,
            free_atlas_pixels, nullptr);
        if (pb) {
            v->atlas_pixbuf = pb;
            v->cat.atlas_rgba = nullptr;
        }
    }
    v->placeholder = make_placeholder((int)v->cat.icon_size);

    for (size_t i = 0; i < v->cat.count && v->children; i++) {
        const sm_catalog_item *item = &v->cat.items[i];
        v->folded_titles[i] = g_utf8_casefold(item->title, -1);

        GtkWidget *child = gtk_flow_box_child_new();
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        gtk_widget_set_size_request(box, 124, -1);
        gtk_widget_set_margin_start(box, 4);
        gtk_widget_set_margin_end(box, 4);
        gtk_widget_set_margin_top(box, 4);
        gtk_widget_set_margin_bottom(box, 4);

        GdkPixbuf *pix = nullptr;
        if (item->has_icon && v->atlas_pixbuf) {
            pix = gdk_pixbuf_new_subpixbuf(v->atlas_pixbuf,
                                           item->icon_x, item->icon_y,
                                           (int)v->cat.icon_size,
                                           (int)v->cat.icon_size);
        }
        if (!pix && v->placeholder) pix = g_object_ref(v->placeholder);
        GtkWidget *image = pix ? gtk_image_new_from_pixbuf(pix) : gtk_image_new();
        if (pix) g_object_unref(pix);
        gtk_widget_set_halign(image, GTK_ALIGN_CENTER);

        GtkWidget *name = gtk_label_new(item->title);
        gtk_label_set_line_wrap(GTK_LABEL(name), TRUE);
        gtk_label_set_line_wrap_mode(GTK_LABEL(name), PANGO_WRAP_WORD_CHAR);
        gtk_label_set_justify(GTK_LABEL(name), GTK_JUSTIFY_CENTER);
        gtk_label_set_max_width_chars(GTK_LABEL(name), 16);
        gtk_label_set_xalign(GTK_LABEL(name), 0.5f);

        GtkWidget *catlbl = gtk_label_new(sm_outfit_category_label(item->category));
        gtk_style_context_add_class(gtk_widget_get_style_context(catlbl), "dim-label");
        gtk_label_set_justify(GTK_LABEL(catlbl), GTK_JUSTIFY_CENTER);
        gtk_label_set_xalign(GTK_LABEL(catlbl), 0.5f);

        GtkWidget *status = gtk_label_new("");
        gtk_style_context_add_class(gtk_widget_get_style_context(status), "dim-label");
        gtk_label_set_justify(GTK_LABEL(status), GTK_JUSTIFY_CENTER);
        gtk_label_set_xalign(GTK_LABEL(status), 0.5f);

        gtk_box_pack_start(GTK_BOX(box), image, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), name, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), catlbl, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), status, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(child), box);

        v->children[i] = child;
        v->images[i] = image;
        v->status_labels[i] = status;
        gtk_container_add(GTK_CONTAINER(v->flow), child);
    }

    gtk_box_pack_start(GTK_BOX(root), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), v->count_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), v->detail_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), filters, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), scrolled, TRUE, TRUE, 0);

    g_object_set_data(G_OBJECT(v->window), "sm-viewer-state", v);
    g_signal_connect(v->window, "destroy", G_CALLBACK(on_viewer_destroy), v);

    g_signal_connect(v->category_combo, "changed", G_CALLBACK(on_filter_changed), v);
    g_signal_connect(v->state_combo, "changed", G_CALLBACK(on_filter_changed), v);
    g_signal_connect(v->search_entry, "changed", G_CALLBACK(on_filter_changed), v);

    /* Show all widgets first so sm_view_gtk_set_unlock's apply_filter call runs once. */
    gtk_widget_show_all(v->window);
    sm_view_gtk_set_unlock(v->window, outfits, unlock_path);
    return v->window;
}
