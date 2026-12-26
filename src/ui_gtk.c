#include "prefs.h"
#include "service.h"
#include "steam.h"
#include "unlock.h"

#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    GtkWidget *window;
    GtkWidget *entry;
    GtkWidget *unlock_btn;
    GtkWidget *restore_btn;
    GtkWidget *progress;
    GtkWidget *status;
    char pending[4096];
    char last_dir[4096];
} app_state;

static void trim_inplace(char *s) {
    size_t start = 0;
    while (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n') start++;
    if (start > 0) memmove(s, s + start, strlen(s + start) + 1);
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
}

static void save_dir_of(app_state *s, const char *path) {
    char *dir = g_path_get_dirname(path);
    if (dir && dir[0] != '\0') {
        snprintf(s->last_dir, sizeof(s->last_dir), "%s", dir);
        sm_prefs_save_last_dir(s->last_dir);
    }
    g_free(dir);
}

static void reset_ui_state(app_state *s, const char *status_msg) {
    s->pending[0] = '\0';
    gtk_widget_set_sensitive(s->unlock_btn, FALSE);
    gtk_widget_set_sensitive(s->restore_btn, FALSE);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(s->progress), 0.0);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(s->progress), "—");
    if (status_msg) gtk_label_set_text(GTK_LABEL(s->status), status_msg);
}

static void apply_result(app_state *s, const char *path, const sm_result *r,
                         const char *prefix, const char *suffix) {
    snprintf(s->pending, sizeof(s->pending), "%s", path);
    gtk_entry_set_text(GTK_ENTRY(s->entry), path);
    gtk_widget_set_sensitive(s->restore_btn, r->has_backup ? TRUE : FALSE);

    size_t have = (r->added <= r->total) ? (r->total - r->added) : 0;
    double frac = (r->total > 0) ? (double)have / (double)r->total : 0.0;
    char ptext[48];
    snprintf(ptext, sizeof(ptext), "%zu / %zu", have, r->total);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(s->progress), frac);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(s->progress), ptext);

    char core[256];
    if (r->added == 0) {
        gtk_widget_set_sensitive(s->unlock_btn, FALSE);
        snprintf(core, sizeof(core), "User %s: Already unlocked (%zu/%zu).",
                 r->steam_id, have, r->total);
    } else {
        gtk_widget_set_sensitive(s->unlock_btn, TRUE);
        snprintf(core, sizeof(core), "User %s: %zu/%zu — %zu to add.",
                 r->steam_id, have, r->total, r->added);
    }

    char msg[640];
    snprintf(msg, sizeof(msg), "%s%s%s",
             prefix ? prefix : "", core, suffix ? suffix : "");
    gtk_label_set_text(GTK_LABEL(s->status), msg);
}

static void inspect_path(app_state *s, const char *raw_path, const char *suffix) {
    char path[4096];
    snprintf(path, sizeof(path), "%s", raw_path ? raw_path : "");
    trim_inplace(path);

    if (path[0] == '\0') {
        reset_ui_state(s, "Select your unlock file.");
        return;
    }

    sm_result r;
    sm_err err = sm_service_inspect(path, &r);
    if (err != SM_OK) {
        char msg[4224];
        snprintf(msg, sizeof(msg), "Error: %s: %s", sm_err_str(err), path);
        reset_ui_state(s, msg);
        return;
    }
    apply_result(s, path, &r, NULL, suffix);
}

static void on_entry_activate(GtkEntry *entry, gpointer user_data) {
    inspect_path((app_state *)user_data, gtk_entry_get_text(entry), NULL);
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
            inspect_path(s, chosen, NULL);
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
    sm_err err = sm_service_unlock(s->pending, &r);
    if (err != SM_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Error: %s", sm_err_str(err));
        gtk_label_set_text(GTK_LABEL(s->status), msg);
        if (sm_service_inspect(s->pending, &r) == SM_OK && r.added > 0) {
            gtk_widget_set_sensitive(s->unlock_btn, TRUE);
        }
        gtk_widget_set_sensitive(s->restore_btn,
                                 sm_service_has_backup(s->pending) ? TRUE : FALSE);
        return;
    }
    /* Unlocked state has 0 missing outfits. */
    r.added = 0;
    apply_result(s, s->pending, &r, NULL, NULL);
}

static void on_restore(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_state *s = (app_state *)user_data;
    if (s->pending[0] == '\0') return;

    sm_result r;
    sm_err err = sm_service_restore(s->pending, &r);
    if (err != SM_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Error: %s", sm_err_str(err));
        gtk_label_set_text(GTK_LABEL(s->status), msg);
        gtk_widget_set_sensitive(s->restore_btn,
                                 sm_service_has_backup(s->pending) ? TRUE : FALSE);
        return;
    }
    apply_result(s, s->pending, &r, "Restored from unlock.bak. ", NULL);
}

static size_t pick_newest_file(const sm_path_list *hits) {
    size_t best = 0;
    int64_t best_mt = sm_service_mtime_ns(hits->items[0]);
    for (size_t i = 1; i < hits->count; i++) {
        int64_t mt = sm_service_mtime_ns(hits->items[i]);
        if (mt > best_mt) {
            best_mt = mt;
            best = i;
        }
    }
    return best;
}

int main(int argc, char **argv) {
    gtk_init(&argc, &argv);

    app_state s;
    memset(&s, 0, sizeof(s));
    sm_prefs_load_last_dir(s.last_dir, sizeof(s.last_dir));

    s.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(s.window), "SM Unlocker");
    gtk_window_set_default_size(GTK_WINDOW(s.window), 540, 300);
    gtk_window_set_position(GTK_WINDOW(s.window), GTK_WIN_POS_CENTER);
    gtk_container_set_border_width(GTK_CONTAINER(s.window), 24);
    g_signal_connect(s.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    /* Centered card prevents stretching when tiled fullscreen on Wayland/4K. */
    GtkWidget *card = gtk_frame_new(NULL);
    gtk_widget_set_halign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(card, 480, -1);
    gtk_container_add(GTK_CONTAINER(s.window), card);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(vbox, 20);
    gtk_widget_set_margin_bottom(vbox, 20);
    gtk_widget_set_margin_start(vbox, 20);
    gtk_widget_set_margin_end(vbox, 20);
    gtk_container_add(GTK_CONTAINER(card), vbox);

    /* Header */
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title),
                         "<span size='x-large' weight='bold'>SM Unlocker</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);

    char sub_text[96];
    snprintf(sub_text, sizeof(sub_text),
             "Unlock all %u Scrap Mechanic outfits", SM_OUTFIT_COUNT);
    GtkWidget *subtitle = gtk_label_new(sub_text);
    gtk_label_set_xalign(GTK_LABEL(subtitle), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(subtitle), "dim-label");

    gtk_box_pack_start(GTK_BOX(header), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(header), subtitle, FALSE, FALSE, 0);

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
    char unlock_label[64];
    snprintf(unlock_label, sizeof(unlock_label), "Unlock all (%u)", SM_OUTFIT_COUNT);
    s.unlock_btn = gtk_button_new_with_label(unlock_label);
    s.restore_btn = gtk_button_new_with_label("Restore .bak");
    gtk_style_context_add_class(gtk_widget_get_style_context(s.unlock_btn), "suggested-action");
    gtk_widget_set_sensitive(s.unlock_btn, FALSE);
    gtk_widget_set_sensitive(s.restore_btn, FALSE);
    gtk_box_pack_start(GTK_BOX(btn_row), s.unlock_btn, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(btn_row), s.restore_btn, TRUE, TRUE, 0);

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
    gtk_box_pack_start(GTK_BOX(vbox), s.progress, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), sep, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), s.status, FALSE, FALSE, 0);

    g_signal_connect(s.entry, "activate", G_CALLBACK(on_entry_activate), &s);
    g_signal_connect(browse_btn, "clicked", G_CALLBACK(on_browse), &s);
    g_signal_connect(s.unlock_btn, "clicked", G_CALLBACK(on_unlock), &s);
    g_signal_connect(s.restore_btn, "clicked", G_CALLBACK(on_restore), &s);

    sm_path_list hits = sm_steam_find_unlock_files();
    if (hits.count == 1) {
        inspect_path(&s, hits.items[0], NULL);
    } else if (hits.count > 1) {
        size_t best = pick_newest_file(&hits);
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
    return 0;
}
