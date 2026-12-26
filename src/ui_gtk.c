#include "fs_util.h"
#include "prefs.h"
#include "service.h"
#include "steam.h"
#include "unlock.h"
#include "view_gtk.h"

#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    GtkWidget *window;
    GtkWidget *subtitle;
    GtkWidget *entry;
    GtkWidget *unlock_btn;
    GtkWidget *restore_btn;
    GtkWidget *progress;
    GtkWidget *status;
    GtkWidget *data_label;
    GtkWidget *game_btn;
    GtkWidget *view_btn;
    GtkWidget *viewer;
    sm_outfit_set outfits;
    char pending[4096];
    char last_dir[4096];
    char game_dir[4096];
    char data_detail[256];
} app_state;

static void update_count_labels(app_state *s) {
    size_t count = sm_outfits_count(&s->outfits);
    char sub[96];
    snprintf(sub, sizeof(sub), "Unlock all %zu Scrap Mechanic customization items", count);
    gtk_label_set_text(GTK_LABEL(s->subtitle), sub);

    char label[64];
    snprintf(label, sizeof(label), "Unlock all (%zu)", count);
    gtk_button_set_label(GTK_BUTTON(s->unlock_btn), label);
}

static void update_data_label(app_state *s) {
    size_t count = sm_outfits_count(&s->outfits);
    char text[4224];
    if (s->outfits.source == SM_OUTFITS_SOURCE_LIVE) {
        const char *path = s->outfits.source_path ? s->outfits.source_path : "survival_items.lua";
        snprintf(text, sizeof(text), "Game data: %zu items loaded from %s", count, path);
        gtk_widget_set_tooltip_text(s->data_label, path);
    } else {
        snprintf(text, sizeof(text),
                 "Warning: %s. Using the built-in %zu-item snapshot. Click Locate game… to refresh.",
                 s->data_detail[0] ? s->data_detail : "Scrap Mechanic game data unavailable",
                 count);
        gtk_widget_set_tooltip_text(s->data_label, nullptr);
    }
    gtk_label_set_text(GTK_LABEL(s->data_label), text);
}

static void save_dir_of(app_state *s, const char *path) {
    char *dir = g_path_get_dirname(path);
    if (dir && dir[0] != '\0') {
        snprintf(s->last_dir, sizeof(s->last_dir), "%s", dir);
        sm_prefs_save_last_dir(s->last_dir);
    }
    g_free(dir);
}

static void refresh_viewer_unlock(app_state *s) {
    if (s->viewer) sm_view_gtk_set_unlock(s->viewer, &s->outfits, s->pending);
}

static void reset_ui_state(app_state *s, const char *status_msg) {
    s->pending[0] = '\0';
    refresh_viewer_unlock(s);
    gtk_widget_set_sensitive(s->unlock_btn, FALSE);
    gtk_widget_set_sensitive(s->restore_btn, FALSE);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(s->progress), 0.0);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(s->progress), "—");
    if (status_msg) gtk_label_set_text(GTK_LABEL(s->status), status_msg);
}

static void apply_result(app_state *s, const char *path, const sm_result *r,
                         bool post_unlock, const char *prefix, const char *suffix) {
    snprintf(s->pending, sizeof(s->pending), "%s", path);
    refresh_viewer_unlock(s);
    gtk_entry_set_text(GTK_ENTRY(s->entry), path);
    gtk_widget_set_sensitive(s->restore_btn, r->has_backup ? TRUE : FALSE);

    size_t remaining = post_unlock ? 0 : r->added;
    size_t have = (remaining <= r->total) ? (r->total - remaining) : 0;
    double frac = (r->total > 0) ? (double)have / (double)r->total : 0.0;
    char ptext[48];
    snprintf(ptext, sizeof(ptext), "%zu / %zu", have, r->total);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(s->progress), frac);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(s->progress), ptext);

    char core[320];
    if (remaining == 0 && (post_unlock || r->crc_valid)) {
        gtk_widget_set_sensitive(s->unlock_btn, FALSE);
        snprintf(core, sizeof(core), "User %s: Already unlocked (%zu/%zu).",
                 r->steam_id, have, r->total);
    } else if (remaining == 0 && !r->crc_valid) {
        gtk_widget_set_sensitive(s->unlock_btn, TRUE);
        snprintf(core, sizeof(core),
                 "User %s: %zu/%zu — CRC mismatch, click Unlock to repair.",
                 r->steam_id, have, r->total);
    } else {
        gtk_widget_set_sensitive(s->unlock_btn, TRUE);
        snprintf(core, sizeof(core), "User %s: %zu/%zu — %zu to add%s.",
                 r->steam_id, have, r->total, remaining,
                 r->crc_valid ? "" : " (CRC mismatch)");
    }

    char msg[640];
    snprintf(msg, sizeof(msg), "%s%s%s",
             prefix ? prefix : "", core, suffix ? suffix : "");
    gtk_label_set_text(GTK_LABEL(s->status), msg);
}

static void inspect_path(app_state *s, const char *raw_path, const char *suffix) {
    char path[4096];
    snprintf(path, sizeof(path), "%s", raw_path ? raw_path : "");
    sm_trim_inplace(path);

    if (path[0] == '\0') {
        reset_ui_state(s, "Select your unlock file.");
        return;
    }

    sm_result r;
    sm_err err = sm_service_inspect(path, &s->outfits, &r);
    if (err != SM_OK) {
        char msg[4224];
        snprintf(msg, sizeof(msg), "Error: %s: %s", sm_err_str(err), path);
        reset_ui_state(s, msg);
        return;
    }
    apply_result(s, path, &r, false, nullptr, suffix);
}

static void on_locate_game(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_state *s = (app_state *)user_data;

    GtkFileChooserNative *dlg = gtk_file_chooser_native_new(
        "Select Scrap Mechanic folder",
        GTK_WINDOW(s->window),
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
        "Select",
        "Cancel");
    if (s->game_dir[0] != '\0') {
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), s->game_dir);
    }

    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *chosen = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (chosen) {
            sm_outfit_set candidate;
            sm_outfits_init(&candidate);
            sm_err err = sm_outfits_load_from_game_dir(chosen, &candidate);
            if (err == SM_OK) {
                if (s->viewer) {
                    gtk_widget_destroy(s->viewer);
                    s->viewer = nullptr;
                }
                sm_outfits_free(&s->outfits);
                s->outfits = candidate;
                snprintf(s->game_dir, sizeof(s->game_dir), "%s", chosen);
                s->data_detail[0] = '\0';
                sm_prefs_save_game_dir(s->game_dir);
                update_count_labels(s);
                update_data_label(s);
                if (s->pending[0] != '\0') {
                    inspect_path(s, s->pending, " Game data reloaded.");
                } else {
                    char msg[4224];
                    snprintf(msg, sizeof(msg),
                             "Game data reloaded: %zu items from %s",
                             sm_outfits_count(&s->outfits), chosen);
                    reset_ui_state(s, msg);
                }
            } else {
                sm_outfits_free(&candidate);
                char msg[4224];
                snprintf(msg, sizeof(msg),
                         "Could not load Scrap Mechanic data from %s: %s",
                         chosen, sm_err_str(err));
                gtk_label_set_text(GTK_LABEL(s->status), msg);
            }
            g_free(chosen);
        }
    }
    g_object_unref(dlg);
}

static void on_view_destroy(GtkWidget *widget, gpointer user_data) {
    app_state *s = (app_state *)user_data;
    if (s->viewer == widget) s->viewer = nullptr;
}

static void on_view_items(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_state *s = (app_state *)user_data;
    if (s->viewer) {
        gtk_window_present(GTK_WINDOW(s->viewer));
        return;
    }
    s->viewer = sm_view_gtk_open(GTK_WINDOW(s->window), &s->outfits,
                                 s->game_dir[0] != '\0' ? s->game_dir : nullptr,
                                 s->pending);
    g_signal_connect(s->viewer, "destroy", G_CALLBACK(on_view_destroy), s);
}

static void on_entry_activate(GtkEntry *entry, gpointer user_data) {
    inspect_path((app_state *)user_data, gtk_entry_get_text(entry), nullptr);
}

static void on_browse(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_state *s = (app_state *)user_data;

    GtkFileChooserNative *dlg = gtk_file_chooser_native_new(
        "Select your unlock file",
        GTK_WINDOW(s->window),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "Open",
        "Cancel");

    /* No file filter: the game file is literally named "unlock". */
    if (s->last_dir[0] != '\0') {
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), s->last_dir);
    } else {
        char *def = sm_steam_default_dir();
        if (def) {
            gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), def);
            free(def);
        }
    }

    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *chosen = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (chosen) {
            save_dir_of(s, chosen);
            inspect_path(s, chosen, nullptr);
            g_free(chosen);
        }
    }
    g_object_unref(dlg);
}

static void on_unlock(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_state *s = (app_state *)user_data;
    if (s->pending[0] == '\0') return;

    gtk_widget_set_sensitive(s->unlock_btn, FALSE);
    gtk_label_set_text(GTK_LABEL(s->status), "Working…");

    sm_result r;
    sm_err err = sm_service_unlock(s->pending, &s->outfits, &r);
    if (err != SM_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Error: %s", sm_err_str(err));
        gtk_label_set_text(GTK_LABEL(s->status), msg);
        if (sm_service_inspect(s->pending, &s->outfits, &r) == SM_OK &&
            (r.added > 0 || !r.crc_valid)) {
            gtk_widget_set_sensitive(s->unlock_btn, TRUE);
        }
        gtk_widget_set_sensitive(s->restore_btn,
                                 sm_service_has_backup(s->pending) ? TRUE : FALSE);
        return;
    }
    apply_result(s, s->pending, &r, true, nullptr, nullptr);
}

static void on_restore(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_state *s = (app_state *)user_data;
    if (s->pending[0] == '\0') return;

    sm_result r;
    sm_err err = sm_service_restore(s->pending, &s->outfits, &r);
    if (err != SM_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Error: %s", sm_err_str(err));
        gtk_label_set_text(GTK_LABEL(s->status), msg);
        gtk_widget_set_sensitive(s->restore_btn,
                                 sm_service_has_backup(s->pending) ? TRUE : FALSE);
        return;
    }
    apply_result(s, s->pending, &r, false, "Restored from unlock.bak. ", nullptr);
}

static void load_initial_outfits(app_state *s) {
    sm_outfits_init(&s->outfits);
    sm_err err = sm_outfits_load_auto(&s->outfits, s->game_dir);
    if (err != SM_OK) {
        snprintf(s->data_detail, sizeof(s->data_detail), "%s", sm_err_str(err));
        sm_err fallback = sm_outfits_load_builtin(&s->outfits);
        if (fallback != SM_OK) {
            snprintf(s->data_detail, sizeof(s->data_detail),
                     "fallback failed: %s", sm_err_str(fallback));
        }
    }
}

int main(int argc, char **argv) {
    gtk_init(&argc, &argv);

    app_state s;
    memset(&s, 0, sizeof(s));
    sm_prefs_load_last_dir(s.last_dir, sizeof(s.last_dir));
    sm_prefs_load_game_dir(s.game_dir, sizeof(s.game_dir));
    load_initial_outfits(&s);

    s.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(s.window), "SM Unlocker");
    gtk_window_set_default_size(GTK_WINDOW(s.window), 560, 380);
    gtk_window_set_position(GTK_WINDOW(s.window), GTK_WIN_POS_CENTER);
    gtk_container_set_border_width(GTK_CONTAINER(s.window), 24);
    g_signal_connect(s.window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);

    /* Centered card prevents stretching when tiled fullscreen on Wayland/4K. */
    GtkWidget *card = gtk_frame_new(nullptr);
    gtk_widget_set_halign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(card, 500, -1);
    gtk_container_add(GTK_CONTAINER(s.window), card);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(vbox, 20);
    gtk_widget_set_margin_bottom(vbox, 20);
    gtk_widget_set_margin_start(vbox, 20);
    gtk_widget_set_margin_end(vbox, 20);
    gtk_container_add(GTK_CONTAINER(card), vbox);

    /* Header */
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *title = gtk_label_new(nullptr);
    gtk_label_set_markup(GTK_LABEL(title),
                         "<span size='x-large' weight='bold'>SM Unlocker</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);

    s.subtitle = gtk_label_new("Unlocking customization items");
    gtk_label_set_xalign(GTK_LABEL(s.subtitle), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(s.subtitle), "dim-label");

    gtk_box_pack_start(GTK_BOX(header), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(header), s.subtitle, FALSE, FALSE, 0);

    /* File row */
    GtkWidget *file_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    s.entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(s.entry), "Path to User_<id>/unlock");
    gtk_entry_set_width_chars(GTK_ENTRY(s.entry), 32);
    GtkWidget *browse_btn = gtk_button_new_with_label("Browse…");
    gtk_box_pack_start(GTK_BOX(file_row), s.entry, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(file_row), browse_btn, FALSE, FALSE, 0);

    /* Action buttons */
    GtkWidget *btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(btn_row), TRUE);
    s.unlock_btn = gtk_button_new_with_label("Unlock all");
    s.restore_btn = gtk_button_new_with_label("Restore .bak");
    s.view_btn = gtk_button_new_with_label("View items…");
    gtk_widget_set_tooltip_text(s.view_btn,
        "See photos, names, and categories of the items being unlocked");
    gtk_style_context_add_class(gtk_widget_get_style_context(s.unlock_btn), "suggested-action");
    gtk_widget_set_sensitive(s.unlock_btn, FALSE);
    gtk_widget_set_sensitive(s.restore_btn, FALSE);
    gtk_box_pack_start(GTK_BOX(btn_row), s.unlock_btn, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(btn_row), s.restore_btn, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(btn_row), s.view_btn, TRUE, TRUE, 0);

    /* Game data row */
    GtkWidget *data_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    s.data_label = gtk_label_new("");
    gtk_label_set_line_wrap(GTK_LABEL(s.data_label), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(s.data_label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(s.data_label), 44);
    gtk_label_set_xalign(GTK_LABEL(s.data_label), 0.0f);
    gtk_widget_set_hexpand(s.data_label, TRUE);
    s.game_btn = gtk_button_new_with_label("Locate game…");
    gtk_box_pack_start(GTK_BOX(data_row), s.data_label, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(data_row), s.game_btn, FALSE, FALSE, 0);

    /* Progress bar */
    s.progress = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(s.progress), TRUE);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(s.progress), "—");

    /* Separator + selectable wrapping status */
    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    s.status = gtk_label_new("Select your unlock file.");
    gtk_label_set_line_wrap(GTK_LABEL(s.status), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(s.status), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(s.status), 54);
    gtk_label_set_xalign(GTK_LABEL(s.status), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(s.status), TRUE);

    gtk_box_pack_start(GTK_BOX(vbox), header, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), file_row, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), btn_row, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), data_row, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), s.progress, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), sep, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), s.status, FALSE, FALSE, 0);

    update_count_labels(&s);
    update_data_label(&s);

    g_signal_connect(s.entry, "activate", G_CALLBACK(on_entry_activate), &s);
    g_signal_connect(browse_btn, "clicked", G_CALLBACK(on_browse), &s);
    g_signal_connect(s.unlock_btn, "clicked", G_CALLBACK(on_unlock), &s);
    g_signal_connect(s.restore_btn, "clicked", G_CALLBACK(on_restore), &s);
    g_signal_connect(s.view_btn, "clicked", G_CALLBACK(on_view_items), &s);
    g_signal_connect(s.game_btn, "clicked", G_CALLBACK(on_locate_game), &s);

    sm_path_list hits = sm_steam_find_unlock_files();
    if (hits.count == 1) {
        inspect_path(&s, hits.items[0], nullptr);
    } else if (hits.count > 1) {
        size_t best = sm_fs_pick_newest((const char *const *)hits.items, hits.count);
        char suffix[128];
        snprintf(suffix, sizeof(suffix),
                 " Found %zu unlock files — showing most recent, Browse to change.",
                 hits.count);
        inspect_path(&s, hits.items[best], suffix);
    }
    sm_path_list_free(&hits);

    gtk_widget_show_all(s.window);
    if (gtk_widget_get_sensitive(s.unlock_btn)) {
        gtk_widget_grab_focus(s.unlock_btn);
    }
    gtk_main();
    if (s.viewer) {
        gtk_widget_destroy(s.viewer);
        s.viewer = nullptr;
    }
    sm_outfits_free(&s.outfits);
    return 0;
}
