/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_decoder.c - LZX stream decompressor (ported from unlzx.c logic).
 */

#include "alzx_internal.h"

#define ALZX_WINDOW_SIZE 0x10000u
#define ALZX_WINDOW_MASK (ALZX_WINDOW_SIZE - 1u)

typedef struct alzx_decoder {
    alzx_bitreader reader;
    alzx_u8 *literal_len;
    alzx_u8 *offset_len;
    alzx_u16 *literal_table;
    alzx_u16 *offset_table;
    alzx_u8 decrunch_method;
    alzx_u32 block_remaining;
    alzx_u32 last_offset;
    alzx_u8 *window;
    size_t window_pos;
} alzx_decoder;

static alzx_decoder *alzx_decoder_new(void)
{
    alzx_decoder *dec;

    dec = (alzx_decoder *)calloc(1, sizeof(alzx_decoder));
    if (!dec) {
        return NULL;
    }
    dec->literal_len = (alzx_u8 *)calloc(ALZX_MAIN_SYMBOLS, 1);
    dec->offset_len = (alzx_u8 *)calloc(ALZX_ALIGNED_SYMBOLS, 1);
    /* Zero the 64K window like unlzx (memset on UnLZX init) and amiga-lzx. */
    dec->window = (alzx_u8 *)calloc(ALZX_WINDOW_SIZE, 1);
    if (!dec->literal_len || !dec->offset_len || !dec->window) {
        free(dec->literal_len);
        free(dec->offset_len);
        free(dec->window);
        free(dec);
        return NULL;
    }
    dec->last_offset = 1;
    return dec;
}

static void alzx_decoder_free(alzx_decoder *dec)
{
    if (!dec) {
        return;
    }
    free(dec->literal_table);
    free(dec->offset_table);
    free(dec->literal_len);
    free(dec->offset_len);
    free(dec->window);
    free(dec);
}

static alzx_status alzx_decoder_read_block_header(alzx_decoder *dec)
{
    alzx_u32 method;
    alzx_u32 len;
    alzx_u32 byte;
    size_t i;
    alzx_status st;

    st = alzx_bitreader_read_bits(&dec->reader, 3, &method);
    if (st != ALZX_OK) {
        return st;
    }
    if (method == 0 || method > 3) {
        return ALZX_ERR_INVALID_ARCHIVE;
    }
    dec->decrunch_method = (alzx_u8)method;

    if (method == 3) {
        for (i = 0; i < ALZX_ALIGNED_SYMBOLS; i++) {
            st = alzx_bitreader_read_bits_u8(&dec->reader, 3, &dec->offset_len[i]);
            if (st != ALZX_OK) {
                return st;
            }
        }
        free(dec->offset_table);
        dec->offset_table = NULL;
        st = alzx_huffman_make_decode_table(ALZX_ALIGNED_SYMBOLS, 7, dec->offset_len,
                                            &dec->offset_table, &i);
        if (st != ALZX_OK) {
            return st;
        }
    }

    len = 0;
    st = alzx_bitreader_read_bits(&dec->reader, 8, &len);
    if (st == ALZX_OK) {
        st = alzx_bitreader_read_bits(&dec->reader, 8, &byte);
    }
    if (st == ALZX_OK) {
        len = (len << 8) | byte;
        st = alzx_bitreader_read_bits(&dec->reader, 8, &byte);
    }
    if (st == ALZX_OK) {
        len = (len << 8) | byte;
        dec->block_remaining = len;
    }
    if (st != ALZX_OK) {
        return st;
    }

    if (method != 1) {
        st = alzx_pretree_decode_section(&dec->reader, ALZX_SECTION_LITERAL,
                                         dec->literal_len, ALZX_LITERAL_SYMBOLS);
        if (st == ALZX_OK) {
            st = alzx_pretree_decode_section(&dec->reader, ALZX_SECTION_MATCH,
                                             dec->literal_len + ALZX_LITERAL_SYMBOLS,
                                             ALZX_MAIN_SYMBOLS - ALZX_LITERAL_SYMBOLS);
        }
        if (st != ALZX_OK) {
            return st;
        }
        free(dec->literal_table);
        dec->literal_table = NULL;
        st = alzx_huffman_make_decode_table(ALZX_MAIN_SYMBOLS, 12, dec->literal_len,
                                            &dec->literal_table, &i);
        if (st != ALZX_OK) {
            return st;
        }
    }
    return ALZX_OK;
}

static alzx_status alzx_decoder_decode_some(alzx_decoder *dec, alzx_buf *out, size_t target)
{
    alzx_u16 symbol;
    alzx_u32 distance;
    alzx_u32 length;
    size_t position_slot;
    size_t length_slot;
    alzx_u32 pbits;
    alzx_u32 lbits;
    alzx_u32 footer;
    alzx_u16 aligned;
    size_t src;
    size_t k;
    alzx_u8 b;
    alzx_status st;

    while (dec->block_remaining > 0 && out->len < target) {
        st = alzx_huffman_decode_symbol(&dec->reader, dec->literal_table, dec->literal_len,
                                        ALZX_MAIN_SYMBOLS, 12, &symbol);
        if (st != ALZX_OK) {
            return st;
        }
        if (symbol < ALZX_LITERAL_SYMBOLS) {
            b = (alzx_u8)symbol;
            st = alzx_buf_push_byte(out, b);
            if (st != ALZX_OK) {
                return st;
            }
            dec->window[dec->window_pos] = b;
            dec->window_pos = (dec->window_pos + 1) & ALZX_WINDOW_MASK;
            dec->block_remaining--;
        } else {
            symbol = (alzx_u16)(symbol - ALZX_LITERAL_SYMBOLS);
            position_slot = symbol & 0x1fu;
            length_slot = (symbol >> 5) & 0x0fu;
            distance = alzx_table_two[position_slot];
            pbits = alzx_table_one[position_slot];
            if (pbits >= 3 && dec->decrunch_method == 3) {
                st = alzx_bitreader_read_bits(&dec->reader, pbits - 3, &footer);
                if (st != ALZX_OK) {
                    return st;
                }
                distance += footer << 3;
                st = alzx_huffman_decode_symbol(&dec->reader, dec->offset_table, dec->offset_len,
                                                ALZX_ALIGNED_SYMBOLS, 7, &aligned);
                if (st != ALZX_OK) {
                    return st;
                }
                distance += aligned;
            } else if (pbits > 0) {
                st = alzx_bitreader_read_bits(&dec->reader, pbits, &footer);
                if (st != ALZX_OK) {
                    return st;
                }
                distance += footer;
            }
            if (distance == 0) {
                distance = dec->last_offset;
            }
            if (distance == 0) {
                return ALZX_ERR_INVALID_ARCHIVE;
            }
            dec->last_offset = distance;
            lbits = alzx_table_one[length_slot];
            length = alzx_table_two[length_slot] + ALZX_MIN_MATCH;
            if (lbits > 0) {
                st = alzx_bitreader_read_bits(&dec->reader, lbits, &footer);
                if (st != ALZX_OK) {
                    return st;
                }
                length += footer;
            }
            if (length > dec->block_remaining) {
                return ALZX_ERR_INVALID_ARCHIVE;
            }
            if (out->len + length > target) {
                return ALZX_ERR_INVALID_ARCHIVE;
            }
            for (k = 0; k < length; k++) {
                src = (dec->window_pos + ALZX_WINDOW_SIZE - distance) & ALZX_WINDOW_MASK;
                b = dec->window[src];
                st = alzx_buf_push_byte(out, b);
                if (st != ALZX_OK) {
                    return st;
                }
                dec->window[dec->window_pos] = b;
                dec->window_pos = (dec->window_pos + 1) & ALZX_WINDOW_MASK;
            }
            dec->block_remaining -= length;
        }
    }
    return ALZX_OK;
}

alzx_status alzx_decoder_decode(
    const alzx_u8 *input,
    size_t input_len,
    size_t expected_len,
    alzx_u8 **out,
    size_t *out_len,
    alzx_progress_fn progress,
    void *progress_ctx
)
{
    alzx_decoder *dec;
    alzx_buf buf;
    alzx_status st;
    size_t target;
    size_t last_report;

    if (!out || !out_len) {
        return ALZX_ERR_INVALID_ARG;
    }
    *out = NULL;
    *out_len = 0;
    if (expected_len == 0) {
        *out = (alzx_u8 *)malloc(1);
        if (!*out) {
            return ALZX_ERR_NO_MEMORY;
        }
        (*out)[0] = 0;
        return ALZX_OK;
    }

    dec = alzx_decoder_new();
    if (!dec) {
        return ALZX_ERR_NO_MEMORY;
    }
    alzx_bitreader_init(&dec->reader, input, input_len);

    alzx_buf_init(&buf);
    target = expected_len;
    last_report = 0;
    while (buf.len < target) {
        if (dec->block_remaining == 0) {
            st = alzx_decoder_read_block_header(dec);
            if (st != ALZX_OK) {
                alzx_buf_free(&buf);
                alzx_decoder_free(dec);
                return st;
            }
            if (dec->block_remaining == 0) {
                alzx_buf_free(&buf);
                alzx_decoder_free(dec);
                return ALZX_ERR_TRUNCATED;
            }
        }
        st = alzx_decoder_decode_some(dec, &buf, target);
        if (st != ALZX_OK) {
            alzx_buf_free(&buf);
            alzx_decoder_free(dec);
            return st;
        }
        if (progress && (buf.len == target || buf.len - last_report >= 65536u)) {
            progress(progress_ctx, buf.len, target);
            last_report = buf.len;
        }
    }

    alzx_decoder_free(dec);
    *out = buf.data;
    *out_len = buf.len;
    return ALZX_OK;
}
