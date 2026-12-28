/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_lz77.c - LZ77 token stream producer and hash chains.
 */

#include "alzx_internal.h"

#define ALZX_HASH_BITS 15
#define ALZX_HASH_SIZE (1u << ALZX_HASH_BITS)
#define ALZX_HASH_MASK (ALZX_HASH_SIZE - 1u)
#define ALZX_HASH_PREV_SIZE 0x10000u

typedef struct alzx_hash_chains {
    alzx_u32 *head;
    alzx_u32 *prev;
} alzx_hash_chains;

static alzx_u32 alzx_hash3(alzx_u8 b0, alzx_u8 b1, alzx_u8 b2)
{
    alzx_u16 h;

    h = 0;
    h = (alzx_u16)((h << 5) ^ b0);
    h = (alzx_u16)((h << 5) ^ b1);
    h = (alzx_u16)((h << 5) ^ b2);
    return (alzx_u32)h & ALZX_HASH_MASK;
}

static alzx_hash_chains *alzx_hash_chains_new(void)
{
    alzx_hash_chains *c;
    size_t i;

    c = (alzx_hash_chains *)malloc(sizeof(alzx_hash_chains));
    if (!c) {
        return NULL;
    }
    c->head = (alzx_u32 *)malloc(ALZX_HASH_SIZE * sizeof(alzx_u32));
    c->prev = (alzx_u32 *)malloc(ALZX_HASH_PREV_SIZE * sizeof(alzx_u32));
    if (!c->head || !c->prev) {
        free(c->head);
        free(c->prev);
        free(c);
        return NULL;
    }
    for (i = 0; i < ALZX_HASH_SIZE; i++) {
        c->head[i] = ALZX_HASH_NONE;
    }
    for (i = 0; i < ALZX_HASH_PREV_SIZE; i++) {
        c->prev[i] = ALZX_HASH_NONE;
    }
    return c;
}

static void alzx_hash_chains_free(alzx_hash_chains *c)
{
    if (!c) {
        return;
    }
    free(c->head);
    free(c->prev);
    free(c);
}

static void alzx_hash_insert(alzx_hash_chains *c, alzx_u32 hash, alzx_u32 pos)
{
    size_t h;
    alzx_u32 prev_pos;

    h = (size_t)(hash & ALZX_HASH_MASK);
    prev_pos = c->head[h];
    c->head[h] = pos;
    c->prev[pos & 0xffffu] = prev_pos;
}

static alzx_u32 alzx_hash_head(const alzx_hash_chains *c, alzx_u32 hash)
{
    return c->head[hash & ALZX_HASH_MASK];
}

static alzx_u32 alzx_hash_prev(const alzx_hash_chains *c, alzx_u32 pos)
{
    return c->prev[pos & 0xffffu];
}

static size_t alzx_chain_walks(const alzx_level_params *level)
{
    if (level->multi_step) {
        return 1024;
    }
    if (level->lazy_threshold >= 7) {
        return 128;
    }
    return 16;
}

static int alzx_match_is_useful(size_t length)
{
    return length >= ALZX_MIN_MATCH;
}

static void alzx_find_longest_match(
    const alzx_u8 *window,
    size_t pos,
    size_t window_len,
    const alzx_hash_chains *chains,
    alzx_u32 hash,
    size_t max_chain_walks,
    size_t *best_len,
    size_t *best_dist
)
{
    size_t max_len;
    size_t walks;
    alzx_u32 candidate;
    size_t dist;
    size_t cand;
    size_t len;

    *best_len = 0;
    *best_dist = 0;
    if (pos + ALZX_MIN_MATCH > window_len) {
        return;
    }
    max_len = window_len - pos;
    if (max_len > ALZX_MAX_MATCH) {
        max_len = ALZX_MAX_MATCH;
    }
    if (max_len < ALZX_MIN_MATCH) {
        return;
    }

    walks = 0;
    candidate = alzx_hash_head(chains, hash);
    while (candidate != ALZX_HASH_NONE && walks < max_chain_walks) {
        if ((size_t)candidate >= pos) {
            candidate = alzx_hash_prev(chains, candidate);
            walks++;
            continue;
        }
        dist = pos - (size_t)candidate;
        if (dist == 0 || dist > ALZX_MAX_MATCH_DISTANCE) {
            break;
        }
        cand = (size_t)candidate;
        if (*best_len >= ALZX_MIN_MATCH) {
            if (window[cand + *best_len] != window[pos + *best_len]) {
                candidate = alzx_hash_prev(chains, candidate);
                walks++;
                continue;
            }
        }
        if (window[cand] != window[pos] || window[cand + 1] != window[pos + 1]) {
            candidate = alzx_hash_prev(chains, candidate);
            walks++;
            continue;
        }
        len = 2;
        while (len < max_len && window[cand + len] == window[pos + len]) {
            len++;
        }
        if (alzx_match_is_useful(len) && len > *best_len) {
            *best_len = len;
            *best_dist = dist;
            if (len >= max_len) {
                break;
            }
        }
        candidate = alzx_hash_prev(chains, candidate);
        walks++;
    }
}

static void alzx_ensure_hashed(
    const alzx_u8 *input,
    size_t input_len,
    alzx_hash_chains *chains,
    size_t *hashed_up_to,
    size_t target
)
{
    size_t limit;
    size_t p;
    alzx_u32 h;

    if (input_len < ALZX_MIN_MATCH) {
        return;
    }
    limit = target + 1;
    if (limit > input_len) {
        limit = input_len;
    }
    if (limit > input_len - (ALZX_MIN_MATCH - 1)) {
        limit = input_len - (ALZX_MIN_MATCH - 1);
    }
    while (*hashed_up_to < limit) {
        p = *hashed_up_to;
        h = alzx_hash3(input[p], input[p + 1], input[p + 2]);
        alzx_hash_insert(chains, h, (alzx_u32)p);
        (*hashed_up_to)++;
    }
}

static int alzx_should_try_lazy(size_t curr_len, const alzx_level_params *level)
{
    size_t curr_excess;

    curr_excess = (curr_len > ALZX_MIN_MATCH) ? (curr_len - ALZX_MIN_MATCH) : 0;
    return (curr_excess < level->lazy_threshold && curr_len < ALZX_MAX_MATCH);
}

static int alzx_lazy_better(
    const alzx_u8 *input,
    size_t input_len,
    alzx_hash_chains *chains,
    size_t *hashed_up_to,
    size_t pos,
    size_t walks,
    size_t curr_len
)
{
    size_t next_pos;
    size_t next_len;
    size_t next_dist;
    alzx_u32 h;

    next_pos = pos + 1;
    if (next_pos + ALZX_MIN_MATCH > input_len) {
        return 0;
    }
    alzx_ensure_hashed(input, input_len, chains, hashed_up_to, next_pos);
    h = alzx_hash3(input[next_pos], input[next_pos + 1], input[next_pos + 2]);
    alzx_find_longest_match(input, next_pos, input_len, chains, h, walks, &next_len, &next_dist);
    if (!alzx_match_is_useful(next_len)) {
        return 0;
    }
    if (next_len == ALZX_MIN_MATCH && next_dist > 29999) {
        return 0;
    }
    return next_len > curr_len;
}

alzx_status alzx_lz77_encode(
    const alzx_u8 *input,
    size_t input_len,
    const alzx_level_params *level,
    alzx_token **tokens_out,
    size_t *token_count_out
)
{
    alzx_hash_chains *chains;
    alzx_token *tokens;
    size_t token_cap;
    size_t token_count;
    size_t hashed_up_to;
    size_t walks;
    size_t pos;
    alzx_u32 h;
    size_t curr_len;
    size_t curr_dist;
    size_t end;
    alzx_token *grown;

    if (!tokens_out || !token_count_out) {
        return ALZX_ERR_INVALID_ARG;
    }
    *tokens_out = NULL;
    *token_count_out = 0;
    if (input_len == 0) {
        return ALZX_OK;
    }

    chains = alzx_hash_chains_new();
    if (!chains) {
        return ALZX_ERR_NO_MEMORY;
    }
    token_cap = (input_len >> 1) + 16;
    tokens = (alzx_token *)malloc(token_cap * sizeof(alzx_token));
    if (!tokens) {
        alzx_hash_chains_free(chains);
        return ALZX_ERR_NO_MEMORY;
    }
    token_count = 0;
    hashed_up_to = 0;
    walks = alzx_chain_walks(level);
    pos = 0;

    while (pos < input_len) {
        alzx_ensure_hashed(input, input_len, chains, &hashed_up_to, pos);
        if (pos + ALZX_MIN_MATCH > input_len) {
            if (token_count >= token_cap) {
                token_cap *= 2;
                grown = (alzx_token *)realloc(tokens, token_cap * sizeof(alzx_token));
                if (!grown) {
                    free(tokens);
                    alzx_hash_chains_free(chains);
                    return ALZX_ERR_NO_MEMORY;
                }
                tokens = grown;
            }
            tokens[token_count].kind = ALZX_TOKEN_LITERAL;
            tokens[token_count].literal = input[pos];
            token_count++;
            pos++;
            continue;
        }
        h = alzx_hash3(input[pos], input[pos + 1], input[pos + 2]);
        alzx_find_longest_match(input, pos, input_len, chains, h, walks, &curr_len, &curr_dist);
        if (!alzx_match_is_useful(curr_len)) {
            if (token_count >= token_cap) {
                token_cap *= 2;
                grown = (alzx_token *)realloc(tokens, token_cap * sizeof(alzx_token));
                if (!grown) {
                    free(tokens);
                    alzx_hash_chains_free(chains);
                    return ALZX_ERR_NO_MEMORY;
                }
                tokens = grown;
            }
            tokens[token_count].kind = ALZX_TOKEN_LITERAL;
            tokens[token_count].literal = input[pos];
            token_count++;
            pos++;
            continue;
        }
        if (alzx_should_try_lazy(curr_len, level) &&
            alzx_lazy_better(input, input_len, chains, &hashed_up_to, pos, walks, curr_len)) {
            if (token_count >= token_cap) {
                token_cap *= 2;
                grown = (alzx_token *)realloc(tokens, token_cap * sizeof(alzx_token));
                if (!grown) {
                    free(tokens);
                    alzx_hash_chains_free(chains);
                    return ALZX_ERR_NO_MEMORY;
                }
                tokens = grown;
            }
            tokens[token_count].kind = ALZX_TOKEN_LITERAL;
            tokens[token_count].literal = input[pos];
            token_count++;
            pos++;
            continue;
        }
        if (token_count >= token_cap) {
            token_cap *= 2;
            grown = (alzx_token *)realloc(tokens, token_cap * sizeof(alzx_token));
            if (!grown) {
                free(tokens);
                alzx_hash_chains_free(chains);
                return ALZX_ERR_NO_MEMORY;
            }
            tokens = grown;
        }
        tokens[token_count].kind = ALZX_TOKEN_MATCH;
        tokens[token_count].length = (alzx_u16)curr_len;
        tokens[token_count].distance = (alzx_u16)curr_dist;
        token_count++;
        end = pos + curr_len;
        if (end > 0) {
            alzx_ensure_hashed(input, input_len, chains, &hashed_up_to, end - 1);
        }
        pos = end;
    }

    alzx_hash_chains_free(chains);
    *tokens_out = tokens;
    *token_count_out = token_count;
    return ALZX_OK;
}

void alzx_lz77_free_tokens(alzx_token *tokens)
{
    free(tokens);
}
