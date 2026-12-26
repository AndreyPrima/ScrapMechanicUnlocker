#include "fs_util.h"
#include "outfits.h"
#include "outfits_internal.h"
#include "steam.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SM_MAX_LUA_SIZE (8u * 1024u * 1024u)
#define SM_MAX_OUTFIT_ENTRIES 65536u
#define SM_TOKEN_CAP 128u

typedef enum : uint8_t {
    TOK_EOF = 0,
    TOK_IDENT,
    TOK_STRING,
    TOK_PUNCT,
    TOK_BAD
} lua_tok_kind;

typedef struct {
    lua_tok_kind kind;
    bool truncated;
    char text[SM_TOKEN_CAP];
} lua_token;

typedef struct {
    const char *data;
    size_t len;
    size_t pos;
} lua_lexer;

static void token_append(lua_token *tok, size_t *used, char c) {
    if (*used + 1 < SM_TOKEN_CAP) {
        tok->text[(*used)++] = c;
        tok->text[*used] = '\0';
    } else {
        tok->truncated = true;
    }
}

static bool long_bracket_at(const lua_lexer *lx, size_t pos, size_t *level, size_t *open_len) {
    if (pos >= lx->len || lx->data[pos] != '[') return false;
    size_t i = pos + 1;
    size_t eq = 0;
    while (i < lx->len && lx->data[i] == '=') {
        eq++;
        i++;
    }
    if (i >= lx->len || lx->data[i] != '[') return false;
    *level = eq;
    *open_len = eq + 2;
    return true;
}

static bool skip_long_bracket(lua_lexer *lx, size_t level) {
    while (lx->pos < lx->len) {
        if (lx->data[lx->pos] == ']') {
            size_t i = lx->pos + 1;
            size_t eq = 0;
            while (i < lx->len && lx->data[i] == '=' && eq < level) {
                eq++;
                i++;
            }
            if (eq == level && i < lx->len && lx->data[i] == ']') {
                lx->pos = i + 1;
                return true;
            }
        }
        lx->pos++;
    }
    return false;
}

static void skip_space_and_comments(lua_lexer *lx) {
    while (lx->pos < lx->len) {
        unsigned char c = (unsigned char)lx->data[lx->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            lx->pos++;
            continue;
        }
        if (lx->pos == 0 && lx->len >= 3 &&
            (unsigned char)lx->data[0] == 0xEF &&
            (unsigned char)lx->data[1] == 0xBB &&
            (unsigned char)lx->data[2] == 0xBF) {
            lx->pos = 3;
            continue;
        }
        if (lx->pos + 1 < lx->len && lx->data[lx->pos] == '-' && lx->data[lx->pos + 1] == '-') {
            lx->pos += 2;
            size_t level = 0, open_len = 0;
            if (long_bracket_at(lx, lx->pos, &level, &open_len)) {
                lx->pos += open_len;
                (void)skip_long_bracket(lx, level);
                continue;
            }
            while (lx->pos < lx->len && lx->data[lx->pos] != '\n') lx->pos++;
            continue;
        }
        break;
    }
}

static bool is_ident_start(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static bool is_ident_char(unsigned char c) {
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

static void lex_next(lua_lexer *lx, lua_token *tok) {
    skip_space_and_comments(lx);
    tok->text[0] = '\0';
    tok->truncated = false;
    if (lx->pos >= lx->len) {
        tok->kind = TOK_EOF;
        return;
    }

    unsigned char c = (unsigned char)lx->data[lx->pos];
    if (is_ident_start(c)) {
        size_t used = 0;
        tok->kind = TOK_IDENT;
        while (lx->pos < lx->len) {
            unsigned char ch = (unsigned char)lx->data[lx->pos];
            if (!is_ident_char(ch)) break;
            token_append(tok, &used, (char)ch);
            lx->pos++;
        }
        return;
    }

    if (c == '"' || c == '\'') {
        char quote = (char)c;
        size_t used = 0;
        lx->pos++;
        tok->kind = TOK_STRING;
        while (lx->pos < lx->len) {
            char ch = lx->data[lx->pos++];
            if (ch == quote) return;
            if (ch == '\\') {
                if (lx->pos >= lx->len) {
                    tok->kind = TOK_BAD;
                    return;
                }
                char esc = lx->data[lx->pos++];
                switch (esc) {
                case 'n': ch = '\n'; break;
                case 'r': ch = '\r'; break;
                case 't': ch = '\t'; break;
                default:  ch = esc; break;
                }
            }
            token_append(tok, &used, ch);
        }
        tok->kind = TOK_BAD;
        return;
    }

    size_t level = 0, open_len = 0;
    if (long_bracket_at(lx, lx->pos, &level, &open_len)) {
        lx->pos += open_len;
        if (!skip_long_bracket(lx, level)) {
            tok->kind = TOK_BAD;
            return;
        }
        tok->kind = TOK_STRING;
        return;
    }

    tok->kind = TOK_PUNCT;
    tok->text[0] = (char)c;
    tok->text[1] = '\0';
    lx->pos++;
}

typedef struct {
    sm_outfit_raw *items;
    size_t count;
    size_t cap;
} raw_outfit_list;

static void raw_outfit_list_free(raw_outfit_list *list) {
    if (!list) return;
    for (size_t i = 0; i < list->count; i++) {
        free(list->items[i].key);
        free(list->items[i].title);
    }
    free(list->items);
    list->items = nullptr;
    list->count = 0;
    list->cap = 0;
}

static sm_err raw_outfit_push(raw_outfit_list *list, const uint8_t uuid[SM_UUID_SIZE],
                              const char *key) {
    if (list->count >= SM_MAX_OUTFIT_ENTRIES) return SM_ERR_TOO_MANY;
    if (list->count == list->cap) {
        size_t ncap = list->cap ? list->cap * 2 : 64;
        if (ncap > SM_MAX_OUTFIT_ENTRIES) ncap = SM_MAX_OUTFIT_ENTRIES;
        sm_outfit_raw *next = (sm_outfit_raw *)realloc(list->items, ncap * sizeof(*next));
        if (!next) return SM_ERR_NOMEM;
        list->items = next;
        list->cap = ncap;
    }
    char *owned_key = nullptr;
    if (key && key[0] != '\0') {
        owned_key = sm_xstrdup(key);
        if (!owned_key) return SM_ERR_NOMEM;
    }
    sm_outfit_raw *entry = &list->items[list->count++];
    memcpy(entry->uuid, uuid, SM_UUID_SIZE);
    entry->key = owned_key;
    entry->title = nullptr;
    return SM_OK;
}

static bool tok_is(const lua_token *tok, lua_tok_kind kind, const char *text) {
    return !tok->truncated && tok->kind == kind && strcmp(tok->text, text) == 0;
}

static sm_err parse_lua_impl(const char *text, size_t len, const char *source_path,
                             sm_outfit_set *set) {
    if (!text || !set) return SM_ERR_IO;

    lua_lexer lx = { .data = text, .len = len, .pos = 0 };
    lua_token tok = {0};
    bool saw_name = false;
    bool expect_brace = false;
    bool found_table = false;

    while (true) {
        lex_next(&lx, &tok);
        if (tok.kind == TOK_BAD) return SM_ERR_GAME_PARSE;
        if (tok.kind == TOK_EOF) break;

        if (expect_brace) {
            if (tok_is(&tok, TOK_PUNCT, "{")) {
                found_table = true;
                break;
            }
            expect_brace = false;
            saw_name = false;
            if (tok_is(&tok, TOK_IDENT, "CUSTOMIZATIONS")) saw_name = true;
            continue;
        }
        if (saw_name) {
            if (tok_is(&tok, TOK_PUNCT, "=")) {
                saw_name = false;
                expect_brace = true;
                continue;
            }
            saw_name = false;
        }
        if (tok_is(&tok, TOK_IDENT, "CUSTOMIZATIONS")) {
            saw_name = true;
        }
    }

    if (!found_table) return SM_ERR_GAME_PARSE;

    raw_outfit_list list = {0};
    int depth = 1;
    int paren_depth = 0;
    int state = 0; /* 0=idle, 1=sm, 2=dot, 3=uuid, 4=dot, 5=new, 6='(', 7=')' */
    char last_ident[SM_TOKEN_CAP] = {0};
    bool have_last_ident = false;
    char entry_key[SM_TOKEN_CAP] = {0};
    bool have_entry_key = false;
    sm_err err = SM_OK;

    while (true) {
        lex_next(&lx, &tok);
        if (tok.kind == TOK_EOF || tok.kind == TOK_BAD) {
            err = SM_ERR_GAME_PARSE;
            break;
        }

        if (tok.kind == TOK_PUNCT && tok.text[0] == '{') {
            depth++;
            if (state != 0) {
                err = SM_ERR_GAME_PARSE;
                break;
            }
            have_last_ident = false;
            last_ident[0] = '\0';
            continue;
        }
        if (tok.kind == TOK_PUNCT && tok.text[0] == '}') {
            depth--;
            if (state != 0) {
                err = SM_ERR_GAME_PARSE;
                break;
            }
            have_last_ident = false;
            last_ident[0] = '\0';
            if (depth == 0) break;
            if (depth == 1) {
                have_entry_key = false;
                entry_key[0] = '\0';
            }
            continue;
        }

        switch (state) {
        case 0:
            if (tok.kind == TOK_PUNCT && tok.text[0] == '(') {
                paren_depth++;
                have_last_ident = false;
                last_ident[0] = '\0';
            } else if (tok.kind == TOK_PUNCT && tok.text[0] == ')') {
                if (paren_depth > 0) paren_depth--;
                have_last_ident = false;
                last_ident[0] = '\0';
            } else if (tok.kind == TOK_PUNCT && tok.text[0] == '=') {
                if (paren_depth == 0 && have_last_ident && (depth == 1 || !have_entry_key)) {
                    sm_copy_text(entry_key, sizeof(entry_key), last_ident);
                    have_entry_key = true;
                }
                have_last_ident = false;
                last_ident[0] = '\0';
            } else if (tok.kind == TOK_PUNCT && (tok.text[0] == ',' || tok.text[0] == ';')) {
                if (paren_depth == 0) {
                    have_last_ident = false;
                    last_ident[0] = '\0';
                    if (depth == 1) {
                        have_entry_key = false;
                        entry_key[0] = '\0';
                    }
                }
            } else if (tok_is(&tok, TOK_IDENT, "sm")) {
                state = 1;
                have_last_ident = false;
                last_ident[0] = '\0';
            } else if (tok.kind == TOK_IDENT) {
                if (paren_depth == 0) {
                    sm_copy_text(last_ident, sizeof(last_ident), tok.text);
                    have_last_ident = true;
                }
            }
            break;
        case 1:
            if (tok_is(&tok, TOK_PUNCT, ".")) state = 2;
            else state = tok_is(&tok, TOK_IDENT, "sm") ? 1 : 0;
            break;
        case 2:
            if (tok_is(&tok, TOK_IDENT, "uuid")) state = 3;
            else state = tok_is(&tok, TOK_IDENT, "sm") ? 1 : 0;
            break;
        case 3:
            if (tok_is(&tok, TOK_PUNCT, ".")) state = 4;
            else state = tok_is(&tok, TOK_IDENT, "sm") ? 1 : 0;
            break;
        case 4:
            if (tok_is(&tok, TOK_IDENT, "new")) state = 5;
            else state = tok_is(&tok, TOK_IDENT, "sm") ? 1 : 0;
            break;
        case 5:
            if (tok_is(&tok, TOK_PUNCT, "(")) state = 6;
            else err = SM_ERR_GAME_PARSE;
            break;
        case 6: {
            if (tok.kind != TOK_STRING || tok.truncated) {
                err = SM_ERR_GAME_PARSE;
                break;
            }
            uint8_t uuid[SM_UUID_SIZE];
            if (!sm_uuid_parse(tok.text, uuid)) {
                err = SM_ERR_GAME_PARSE;
                break;
            }
            err = raw_outfit_push(&list, uuid, have_entry_key ? entry_key : nullptr);
            if (err == SM_OK) state = 7;
            break;
        }
        case 7:
            if (tok_is(&tok, TOK_PUNCT, ")")) {
                state = 0;
                if (depth == 1) {
                    have_entry_key = false;
                    entry_key[0] = '\0';
                }
            } else {
                err = SM_ERR_GAME_PARSE;
            }
            break;
        }
        if (err != SM_OK) break;
    }

    if (err != SM_OK) {
        raw_outfit_list_free(&list);
        return err;
    }
    if (list.count == 0) {
        raw_outfit_list_free(&list);
        return SM_ERR_NO_OUTFITS;
    }

    char *owned_path = nullptr;
    if (source_path) {
        owned_path = sm_xstrdup(source_path);
        if (!owned_path) {
            raw_outfit_list_free(&list);
            return SM_ERR_NOMEM;
        }
    }
    return sm_outfits_adopt(set, list.items, list.count,
                            SM_OUTFITS_SOURCE_LIVE, owned_path);
}

sm_err sm_outfits_parse_lua(const char *text, size_t len, sm_outfit_set *set) {
    return parse_lua_impl(text, len, nullptr, set);
}

static bool ends_with(const char *s, const char *suffix) {
    size_t ls = strlen(s), lf = strlen(suffix);
    return ls >= lf && strcmp(s + ls - lf, suffix) == 0;
}

static char *game_lua_path_from_dir(const char *game_dir) {
    if (!game_dir || game_dir[0] == '\0') return nullptr;
    if (ends_with(game_dir, "survival_items.lua")) return sm_xstrdup(game_dir);
    return sm_join_path(game_dir, "Survival/Scripts/game/survival_items.lua");
}

static sm_err read_and_parse_lua_file(const char *path, sm_outfit_set *set) {
    uint8_t *buf = nullptr;
    size_t len = 0;
    sm_err err = sm_fs_read_file(path, SM_MAX_LUA_SIZE, true,
                                 SM_ERR_GAME_NOT_FOUND, &buf, &len, nullptr);
    if (err != SM_OK) return err;
    err = parse_lua_impl((const char *)buf, len, path, set);
    free(buf);
    return err;
}

sm_err sm_outfits_load_lua_file(const char *path, sm_outfit_set *set) {
    if (!path || path[0] == '\0' || !set) return SM_ERR_GAME_NOT_FOUND;
    return read_and_parse_lua_file(path, set);
}

sm_err sm_outfits_load_from_game_dir(const char *game_dir, sm_outfit_set *set) {
    if (!game_dir || game_dir[0] == '\0' || !set) return SM_ERR_GAME_NOT_FOUND;
    char *path = game_lua_path_from_dir(game_dir);
    if (!path) return SM_ERR_NOMEM;
    sm_err err = SM_ERR_GAME_NOT_FOUND;
    if (sm_fs_is_reg_file(path)) {
        err = read_and_parse_lua_file(path, set);
    }
    free(path);
    return err;
}

sm_err sm_outfits_load_auto(sm_outfit_set *set, const char *preferred_game_dir) {
    if (!set) return SM_ERR_IO;

    if (preferred_game_dir && preferred_game_dir[0] != '\0') {
        sm_err err = sm_outfits_load_from_game_dir(preferred_game_dir, set);
        if (err == SM_OK) return SM_OK;
        if (err != SM_ERR_GAME_NOT_FOUND) return err;
    }

    sm_path_list games = sm_steam_find_game_files();
    if (games.count == 0) {
        sm_path_list_free(&games);
        return SM_ERR_GAME_NOT_FOUND;
    }

    size_t best = sm_fs_pick_newest((const char *const *)games.items, games.count);

    sm_err err = sm_outfits_load_lua_file(games.items[best], set);
    sm_path_list_free(&games);
    return err;
}
