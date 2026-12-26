#ifndef SM_OUTFITS_INTERNAL_H
#define SM_OUTFITS_INTERNAL_H

#include "outfits.h"

/* One parsed Lua entry. On success, sm_outfits_adopt takes ownership of the
 * whole array and of every key/title pointer inside it. */
typedef struct {
    uint8_t uuid[SM_UUID_SIZE];
    char *key;
    char *title;
} sm_outfit_raw;

/* Sorts/dedups raw by UUID, builds a sorted byte table + aligned metadata. */
sm_err sm_outfits_adopt(sm_outfit_set *set, sm_outfit_raw *raw, size_t count,
                        sm_outfits_source source, char *source_path);

#endif /* SM_OUTFITS_INTERNAL_H */
