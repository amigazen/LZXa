/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_internal.h - Shared internal declarations for the alzx library.
 */

#ifndef ALZX_INTERNAL_H
#define ALZX_INTERNAL_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "alzx.h"

typedef unsigned char  alzx_u8;
typedef unsigned short alzx_u16;
typedef unsigned int   alzx_u32;

#define ALZX_U32_MASK 0xffffffffu

#define ALZX_MIN_MATCH          3
#define ALZX_MAX_MATCH          258
#define ALZX_MAX_MATCH_DISTANCE 0xfefcu
#define ALZX_BLOCK_TOKEN_LIMIT  0x7ff8u
#define ALZX_MAIN_SYMBOLS       768
#define ALZX_LITERAL_SYMBOLS    256
#define ALZX_ALIGNED_SYMBOLS    8
#define ALZX_PRETREE_SYMBOLS    20
#define ALZX_SLOT_LOOKUP_LEN    512
#define ALZX_INFO_HEADER_LEN    10
#define ALZX_ENTRY_HEADER_LEN   31
#define ALZX_HASH_NONE          0xfffffffful

typedef struct alzx_buf {
    alzx_u8 *data;
    size_t len;
    size_t cap;
} alzx_buf;

typedef struct alzx_level_params {
    alzx_u16 lazy_threshold;
    int multi_step;
} alzx_level_params;

alzx_status alzx_buf_init(alzx_buf *b);
alzx_status alzx_buf_reserve(alzx_buf *b, size_t need);
alzx_status alzx_buf_append(alzx_buf *b, const alzx_u8 *src, size_t n);
alzx_status alzx_buf_push_byte(alzx_buf *b, alzx_u8 v);
void alzx_buf_free(alzx_buf *b);

alzx_level_params alzx_level_params_for(alzx_level level);

void alzx_build_slot_lookup(alzx_u8 table[ALZX_SLOT_LOOKUP_LEN]);
alzx_u8 alzx_position_slot(const alzx_u8 table[ALZX_SLOT_LOOKUP_LEN], alzx_u32 pos);
alzx_u8 alzx_length_slot(const alzx_u8 table[ALZX_SLOT_LOOKUP_LEN], size_t raw_len);

extern alzx_u8 alzx_table_one[32];
extern alzx_u32 alzx_table_two[32];
extern alzx_u32 alzx_table_three[16];

alzx_u32 alzx_crc32(const alzx_u8 *buf, size_t len);

/* LZX/unlzx chained header CRC: *sum starts at 0, accumulates in place. */
void alzx_crc32_accum(alzx_u32 *sum, const alzx_u8 *buf, size_t len);

/* When non-zero, emit CRC calculation trace to stderr. */
extern int alzx_crc_debug;
void alzx_set_crc_debug(int on);
void alzx_crc_debug_selftest(void);
int alzx_crc32_probe_ok(void);

/* Running CRC without final complement (zlib style). */
alzx_u32 alzx_crc32_update(alzx_u32 running, const alzx_u8 *buf, size_t len);
alzx_u32 alzx_crc32_finalize(alzx_u32 running);

typedef struct alzx_bitwriter {
    alzx_buf *out;
    alzx_u32 buffer;
    alzx_u32 bit_count;
} alzx_bitwriter;

typedef struct alzx_bitreader {
    const alzx_u8 *data;
    size_t len;
    size_t pos;
    alzx_u32 control;
    long shift;
    int eof;
} alzx_bitreader;

void alzx_bitwriter_init(alzx_bitwriter *w, alzx_buf *out);
alzx_status alzx_bitwriter_write_bits(alzx_bitwriter *w, alzx_u32 value, alzx_u32 n);
alzx_status alzx_bitwriter_flush_word(alzx_bitwriter *w);

void alzx_bitreader_init(alzx_bitreader *r, const alzx_u8 *data, size_t len);
alzx_status alzx_bitreader_peek_bits(alzx_bitreader *r, alzx_u32 n, alzx_u32 *value);
alzx_status alzx_bitreader_consume_bits(alzx_bitreader *r, alzx_u32 n);
alzx_status alzx_bitreader_read_bits(alzx_bitreader *r, alzx_u32 n, alzx_u32 *value);
alzx_status alzx_bitreader_read_bits_u8(alzx_bitreader *r, alzx_u32 n, alzx_u8 *value);

alzx_status alzx_huffman_build_lengths(const alzx_u32 *freqs, size_t n, alzx_u8 max_len, alzx_u8 *lengths);
void alzx_huffman_canonical_codes(const alzx_u8 *lengths, size_t n, alzx_u32 *codes, alzx_u32 *reversed);
alzx_u32 alzx_reverse_bits(alzx_u32 value, alzx_u32 n);

alzx_status alzx_huffman_make_decode_table(
    size_t number_symbols,
    alzx_u32 table_size,
    const alzx_u8 *lengths,
    alzx_u16 **table_out,
    size_t *table_len_out
);

alzx_status alzx_huffman_decode_symbol(
    alzx_bitreader *reader,
    const alzx_u16 *table,
    const alzx_u8 *lengths,
    size_t number_symbols,
    alzx_u32 table_size,
    alzx_u16 *symbol_out
);

typedef enum alzx_pretree_section {
    ALZX_SECTION_LITERAL,
    ALZX_SECTION_MATCH
} alzx_pretree_section;

alzx_status alzx_pretree_encode_section(
    alzx_bitwriter *writer,
    alzx_pretree_section section,
    const alzx_u8 *prev,
    const alzx_u8 *curr,
    size_t count
);

alzx_status alzx_pretree_decode_section(
    alzx_bitreader *reader,
    alzx_pretree_section section,
    alzx_u8 *out,
    size_t count
);

typedef enum alzx_token_kind {
    ALZX_TOKEN_LITERAL,
    ALZX_TOKEN_MATCH
} alzx_token_kind;

typedef struct alzx_token {
    alzx_token_kind kind;
    alzx_u8 literal;
    alzx_u16 length;
    alzx_u16 distance;
} alzx_token;

alzx_status alzx_lz77_encode(
    const alzx_u8 *input,
    size_t input_len,
    const alzx_level_params *level,
    alzx_token **tokens_out,
    size_t *token_count_out
);

void alzx_lz77_free_tokens(alzx_token *tokens);

alzx_status alzx_decoder_decode(
    const alzx_u8 *input,
    size_t input_len,
    size_t expected_len,
    alzx_u8 **out,
    size_t *out_len,
    alzx_progress_fn progress,
    void *progress_ctx
);

alzx_status alzx_encode_stream(
    const alzx_u8 *plain,
    size_t plain_len,
    alzx_level level,
    alzx_buf *out
);

alzx_status alzx_latin1_from_utf8(const char *s, alzx_u8 **out, size_t *out_len);
alzx_status alzx_utf8_from_latin1(const alzx_u8 *s, size_t s_len, char **out);

#endif /* ALZX_INTERNAL_H */
