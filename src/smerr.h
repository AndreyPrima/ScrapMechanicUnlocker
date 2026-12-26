#ifndef SM_ERR_H
#define SM_ERR_H

#include <stdint.h>

typedef enum : uint8_t {
    SM_OK = 0,
    SM_ERR_IO,
    SM_ERR_TOO_SMALL,
    SM_ERR_BAD_MAGIC,
    SM_ERR_TRUNCATED,
    SM_ERR_CRC_MISMATCH,
    SM_ERR_BAD_STEAM_ID,
    SM_ERR_NO_STEAM_ID,
    SM_ERR_BAD_UUID,
    SM_ERR_NOMEM,
    SM_ERR_GAME_NOT_FOUND,
    SM_ERR_GAME_PARSE,
    SM_ERR_NO_OUTFITS,
    SM_ERR_TOO_MANY
} sm_err;

[[nodiscard]] const char *sm_err_str(sm_err err);

#endif /* SM_ERR_H */
