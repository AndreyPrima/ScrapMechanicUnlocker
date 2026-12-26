#ifndef SM_OUTFITS_H
#define SM_OUTFITS_H

#include <stddef.h>
#include <stdint.h>

#define SM_OUTFIT_COUNT 252u
#define SM_UUID_SIZE    16u

/* Returns pointer to SM_OUTFIT_COUNT sorted raw 16-byte UUIDs (contiguous). */
const uint8_t *sm_outfits_sorted_bytes(void);

/* Returns index [0, SM_OUTFIT_COUNT-1] if raw 16-byte uuid exists, else -1. */
int sm_outfits_find(const uint8_t uuid[SM_UUID_SIZE]);

#endif /* SM_OUTFITS_H */
