#ifndef SM_UNLOCK_H
#define SM_UNLOCK_H

#include "outfits.h"
#include "smerr.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SM_UNLOCK_MAGIC       1u
#define SM_UNLOCK_HEADER_SIZE 12u

/* Streaming IEEE 802.3 CRC32. Start with crc=0. */
[[nodiscard]] uint32_t sm_crc32_update(uint32_t crc, const uint8_t *buf, size_t len);

/* Strict decimal uint64 SteamID parser (trims ASCII whitespace, rejects signs/junk/overflow). */
[[nodiscard]] sm_err sm_parse_steam_id64(const char *s, uint64_t *out);

/* Extracts <digits> from the rightmost exact .../User_<digits>/... path segment. */
[[nodiscard]] sm_err sm_unlock_extract_steam_id(const char *path, char *out, size_t out_cap);

/* Generates an unlock buffer for all UUIDs in the loaded outfit set. Caller frees *out. */
[[nodiscard]] sm_err sm_unlock_generate_all(const char *steam_id,
                                            const sm_outfit_set *outfits,
                                            uint8_t **out, size_t *out_len);

/* Generates an unlock buffer merging outfits with existing valid unlock data
 * (preserving unknown/legacy UUIDs), deduped + sorted. Caller frees *out. */
[[nodiscard]] sm_err sm_unlock_merge_generate(const char *steam_id,
                                              const sm_outfit_set *outfits,
                                              const uint8_t *existing_data,
                                              size_t existing_len,
                                              uint8_t **out, size_t *out_len,
                                              size_t *out_count);

/* Generates unlock bytes for an explicit UUID array (deduped + sorted). Caller frees *out. */
[[nodiscard]] sm_err sm_unlock_generate(const char *steam_id,
                                        const uint8_t *uuids, size_t count,
                                        uint8_t **out, size_t *out_len);

/* Validates header/count and computes before/missing counts for outfits. */
[[nodiscard]] sm_err sm_unlock_inspect_buf(const sm_outfit_set *outfits,
                                           const uint8_t *data, size_t len,
                                           size_t *out_before, size_t *out_missing);

/* Verifies header, truncation bounds, and CRC32 for steam_id. */
[[nodiscard]] sm_err sm_unlock_verify_crc(const uint8_t *data, size_t len, const char *steam_id);

/* Marks which sorted outfits are present in an unlock buffer.
 * present must hold at least sm_outfits_count(outfits) entries. */
[[nodiscard]] sm_err sm_unlock_presence_buf(const sm_outfit_set *outfits,
                                            const uint8_t *data, size_t len,
                                            bool *present, size_t *out_present_count);

#endif /* SM_UNLOCK_H */
