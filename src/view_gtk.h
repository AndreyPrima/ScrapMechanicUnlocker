#ifndef SM_VIEW_GTK_H
#define SM_VIEW_GTK_H

#include "outfits.h"

#include <gtk/gtk.h>

/* Opens a non-modal gallery window showing the loaded outfits with photos
 * from the installed game when available. The viewer builds its own catalog
 * snapshot and owns all of its state until the window is destroyed. */
GtkWidget *sm_view_gtk_open(GtkWindow *parent, const sm_outfit_set *outfits,
                            const char *game_dir, const char *unlock_path);

/* Refreshes which items are marked as already present in unlock_path. */
void sm_view_gtk_set_unlock(GtkWidget *viewer, const sm_outfit_set *outfits,
                            const char *unlock_path);

#endif /* SM_VIEW_GTK_H */
