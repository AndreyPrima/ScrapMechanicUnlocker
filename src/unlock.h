#ifndef SM_UNLOCK_H
#define SM_UNLOCK_H

#include "outfits.h"

#include <stddef.h>
#include <stdint.h>

#define SM_UNLOCK_MAGIC       1u
#define SM_UNLOCK_HEADER_SIZE 12u
#define SM_UNLOCK_FULL_SIZE   (SM_UNLOCK_HEADER_SIZE + SM_OUTFIT_COUNT * SM_UUID_SIZE)

typedef enum {
    SM_OK = 0,
    SM_ERR_IO,
    SM_ERR_TOO_SMALL,
    SM_ERR_BAD_MAGIC,
    SM_ERR_TRUNCATED,
    SM_ERR_CRC_MISMATCH,
    SM_ERR_BAD_STEAM_ID,
    SM_ERR_NO_STEAM_ID,
    SM_ERR_BAD_UUID,
    SM_ERR_NOMEM
} sm_err;

const char *sm_err_str(sm_err err);

/* Streaming IEEE 802.3 CRC32. Start with crc=0. */
uint32_t sm_crc32_update(uint32_t crc, const uint8_t *buf, size_t len);

/* Strict decimal uint64 SteamID parser (trims ASCII whitespace, rejects signs/junk/overflow). */
sm_err sm_parse_steam_id64(const char *s, uint64_t *out);


/* Extracts <digits> from the rightmost exact .../User_<digits>/... path segment. */
sm_err sm_unlock_extract_steam_id(const char *path, char *out, size_t out_cap);

/* Zero-alloc generation of the full 252-outfit unlock buffer. */
sm_err sm_unlock_generate_full(const char *steam_id, uint8_t out[SM_UNLOCK_FULL_SIZE]);

/* Generates unlock bytes for an explicit UUID array (deduped + sorted). Caller frees *out. */
sm_err sm_unlock_generate(const char *steam_id, const uint8_t *uuids, size_t count,
                          uint8_t **out, size_t *out_len);

/* Validates header/count and computes before/missing counts using a 32-byte stack bitset. */
sm_err sm_unlock_inspect_buf(const uint8_t *data, size_t len,
                             size_t *out_before, size_t *out_missing);

/* Verifies header, truncation bounds, and CRC32 for steam_id. */
sm_err sm_unlock_verify_crc(const uint8_t *data, size_t len, const char *steam_id);

#endif /* SM_UNLOCK_H */
