/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_block.c - LZX compressed block writer (type 2 verbatim blocks).
 */

#include "alzx_internal.h"

typedef struct alzx_block_ws {
    alzx_u32 *freqs;
    alzx_u8 *prev_lengths;
    alzx_u8 *new_lengths;
    alzx_u32 *codes;
    alzx_u32 *reversed;
} alzx_block_ws;

typedef struct alzx_encode_ws {
    alzx_u8 *main_lengths;
    alzx_u8 *slot_lookup;
    alzx_block_ws *block;
} alzx_encode_ws;

static alzx_block_ws *alzx_block_ws_new(void)
{
    alzx_block_ws *ws;

    ws = (alzx_block_ws *)calloc(1, sizeof(alzx_block_ws));
    if (!ws) {
        return NULL;
    }
    ws->freqs = (alzx_u32 *)malloc(ALZX_MAIN_SYMBOLS * sizeof(alzx_u32));
    ws->prev_lengths = (alzx_u8 *)malloc(ALZX_MAIN_SYMBOLS);
    ws->new_lengths = (alzx_u8 *)malloc(ALZX_MAIN_SYMBOLS);
    ws->codes = (alzx_u32 *)malloc(ALZX_MAIN_SYMBOLS * sizeof(alzx_u32));
    ws->reversed = (alzx_u32 *)malloc(ALZX_MAIN_SYMBOLS * sizeof(alzx_u32));
    if (!ws->freqs || !ws->prev_lengths || !ws->new_lengths || !ws->codes || !ws->reversed) {
        free(ws->freqs);
        free(ws->prev_lengths);
        free(ws->new_lengths);
        free(ws->codes);
        free(ws->reversed);
        free(ws);
        return NULL;
    }
    return ws;
}

static void alzx_block_ws_free(alzx_block_ws *ws)
{
    if (!ws) {
        return;
    }
    free(ws->freqs);
    free(ws->prev_lengths);
    free(ws->new_lengths);
    free(ws->codes);
    free(ws->reversed);
    free(ws);
}

static alzx_encode_ws *alzx_encode_ws_new(void)
{
    alzx_encode_ws *ws;

    ws = (alzx_encode_ws *)calloc(1, sizeof(alzx_encode_ws));
    if (!ws) {
        return NULL;
    }
    ws->main_lengths = (alzx_u8 *)calloc(ALZX_MAIN_SYMBOLS, 1);
    ws->slot_lookup = (alzx_u8 *)malloc(ALZX_SLOT_LOOKUP_LEN);
    ws->block = alzx_block_ws_new();
    if (!ws->main_lengths || !ws->slot_lookup || !ws->block) {
        free(ws->main_lengths);
        free(ws->slot_lookup);
        alzx_block_ws_free(ws->block);
        free(ws);
        return NULL;
    }
    alzx_build_slot_lookup(ws->slot_lookup);
    return ws;
}

static void alzx_encode_ws_free(alzx_encode_ws *ws)
{
    if (!ws) {
        return;
    }
    free(ws->main_lengths);
    free(ws->slot_lookup);
    alzx_block_ws_free(ws->block);
    free(ws);
}

static void alzx_collect_freqs(
    const alzx_u8 *slot_lookup,
    const alzx_token *tokens,
    size_t token_count,
    alzx_u32 *freqs
)
{
    size_t i;
    size_t raw_len;
    alzx_u32 raw_pos;
    alzx_u8 pslot;
    alzx_u8 lslot;
    size_t sym;

    memset(freqs, 0, ALZX_MAIN_SYMBOLS * sizeof(alzx_u32));
    for (i = 0; i < token_count; i++) {
        if (tokens[i].kind == ALZX_TOKEN_LITERAL) {
            freqs[tokens[i].literal]++;
        } else {
            raw_len = tokens[i].length;
            raw_pos = tokens[i].distance;
            pslot = alzx_position_slot(slot_lookup, raw_pos);
            lslot = alzx_length_slot(slot_lookup, raw_len);
            sym = ALZX_LITERAL_SYMBOLS + ((size_t)lslot << 5) + pslot;
            freqs[sym]++;
        }
    }
}

static size_t alzx_token_source_len(const alzx_token *tokens, size_t token_count)
{
    size_t i;
    size_t total;

    total = 0;
    for (i = 0; i < token_count; i++) {
        if (tokens[i].kind == ALZX_TOKEN_LITERAL) {
            total++;
        } else {
            total += tokens[i].length;
        }
    }
    return total;
}

static alzx_status alzx_block_write(
    alzx_bitwriter *writer,
    alzx_u8 *main_lengths,
    const alzx_u8 *slot_lookup,
    alzx_block_ws *ws,
    const alzx_token *tokens,
    size_t token_count
)
{
    size_t source_len;
    alzx_u32 len;
    size_t i;
    size_t sym;
    alzx_u8 pslot;
    alzx_u8 lslot;
    alzx_u32 pbits;
    alzx_u32 lbits;
    alzx_u32 mask;
    alzx_status st;

    if (token_count == 0) {
        return ALZX_OK;
    }

    alzx_collect_freqs(slot_lookup, tokens, token_count, ws->freqs);
    source_len = alzx_token_source_len(tokens, token_count);
    memcpy(ws->prev_lengths, main_lengths, ALZX_MAIN_SYMBOLS);
    st = alzx_huffman_build_lengths(ws->freqs, ALZX_MAIN_SYMBOLS, 16, ws->new_lengths);
    if (st != ALZX_OK) {
        return st;
    }
    memcpy(main_lengths, ws->new_lengths, ALZX_MAIN_SYMBOLS);

    st = alzx_bitwriter_write_bits(writer, 2, 3);
    if (st != ALZX_OK) {
        return st;
    }
    len = (alzx_u32)source_len;
    st = alzx_bitwriter_write_bits(writer, (len >> 16) & 0xffu, 8);
    if (st == ALZX_OK) {
        st = alzx_bitwriter_write_bits(writer, (len >> 8) & 0xffu, 8);
    }
    if (st == ALZX_OK) {
        st = alzx_bitwriter_write_bits(writer, len & 0xffu, 8);
    }
    if (st != ALZX_OK) {
        return st;
    }

    st = alzx_pretree_encode_section(writer, ALZX_SECTION_LITERAL,
                                     ws->prev_lengths, ws->new_lengths, ALZX_LITERAL_SYMBOLS);
    if (st != ALZX_OK) {
        return st;
    }
    st = alzx_pretree_encode_section(writer, ALZX_SECTION_MATCH,
                                     ws->prev_lengths + ALZX_LITERAL_SYMBOLS,
                                     ws->new_lengths + ALZX_LITERAL_SYMBOLS,
                                     ALZX_MAIN_SYMBOLS - ALZX_LITERAL_SYMBOLS);
    if (st != ALZX_OK) {
        return st;
    }

    alzx_huffman_canonical_codes(ws->new_lengths, ALZX_MAIN_SYMBOLS, ws->codes, ws->reversed);
    for (i = 0; i < token_count; i++) {
        if (tokens[i].kind == ALZX_TOKEN_LITERAL) {
            sym = tokens[i].literal;
            st = alzx_bitwriter_write_bits(writer, ws->reversed[sym], ws->new_lengths[sym]);
        } else {
            sym = tokens[i].length;
            pslot = alzx_position_slot(slot_lookup, tokens[i].distance);
            lslot = alzx_length_slot(slot_lookup, sym);
            sym = ALZX_LITERAL_SYMBOLS + ((size_t)lslot << 5) + pslot;
            st = alzx_bitwriter_write_bits(writer, ws->reversed[sym], ws->new_lengths[sym]);
            if (st == ALZX_OK) {
                pbits = alzx_table_one[pslot];
                if (pbits > 0) {
                    mask = alzx_table_three[pbits];
                    st = alzx_bitwriter_write_bits(writer, tokens[i].distance & mask, pbits);
                }
            }
            if (st == ALZX_OK) {
                lbits = alzx_table_one[lslot];
                if (lbits > 0) {
                    mask = alzx_table_three[lbits];
                    st = alzx_bitwriter_write_bits(writer,
                        ((alzx_u32)(tokens[i].length - ALZX_MIN_MATCH)) & mask, lbits);
                }
            }
        }
        if (st != ALZX_OK) {
            return st;
        }
    }
    return ALZX_OK;
}

alzx_status alzx_encode_stream(
    const alzx_u8 *plain,
    size_t plain_len,
    alzx_level level,
    alzx_buf *out
)
{
    alzx_level_params params;
    alzx_token *tokens;
    size_t token_count;
    size_t offset;
    alzx_encode_ws *ws;
    alzx_bitwriter bw;
    alzx_status st;

    ws = alzx_encode_ws_new();
    if (!ws) {
        return ALZX_ERR_NO_MEMORY;
    }
    params = alzx_level_params_for(level);
    st = alzx_lz77_encode(plain, plain_len, &params, &tokens, &token_count);
    if (st != ALZX_OK) {
        alzx_encode_ws_free(ws);
        return st;
    }
    alzx_bitwriter_init(&bw, out);
    offset = 0;
    while (offset < token_count) {
        size_t chunk;

        chunk = token_count - offset;
        if (chunk > ALZX_BLOCK_TOKEN_LIMIT) {
            chunk = ALZX_BLOCK_TOKEN_LIMIT;
        }
        st = alzx_block_write(&bw, ws->main_lengths, ws->slot_lookup, ws->block,
                              tokens + offset, chunk);
        if (st != ALZX_OK) {
            break;
        }
        offset += chunk;
    }
    if (st == ALZX_OK) {
        st = alzx_bitwriter_flush_word(&bw);
    }
    alzx_lz77_free_tokens(tokens);
    alzx_encode_ws_free(ws);
    return st;
}
