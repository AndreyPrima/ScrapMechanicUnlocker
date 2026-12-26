#include "smerr.h"

const char *sm_err_str(sm_err err) {
    switch (err) {
    case SM_OK:                return "ok";
    case SM_ERR_IO:            return "I/O error";
    case SM_ERR_TOO_SMALL:     return "file too small";
    case SM_ERR_BAD_MAGIC:     return "not an unlock file";
    case SM_ERR_TRUNCATED:     return "unlock file is truncated";
    case SM_ERR_CRC_MISMATCH:  return "unlock file CRC mismatch";
    case SM_ERR_BAD_STEAM_ID:  return "invalid Steam ID";
    case SM_ERR_NO_STEAM_ID:   return "could not determine Steam ID from path (expected .../User_<id>/...)";
    case SM_ERR_BAD_UUID:      return "invalid UUID";
    case SM_ERR_NOMEM:         return "out of memory";
    case SM_ERR_GAME_NOT_FOUND:return "Scrap Mechanic game data not found";
    case SM_ERR_GAME_PARSE:    return "could not parse customization data from survival_items.lua";
    case SM_ERR_NO_OUTFITS:    return "customization table contains no outfits";
    case SM_ERR_TOO_MANY:      return "customization table contains too many entries";
    }
    return "unknown error";
}
