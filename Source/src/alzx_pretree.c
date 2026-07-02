/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_pretree.c - Pretree-compressed Huffman length delta encoding.
 */

#include "alzx_internal.h"

#define ALZX_PRETREE_OPS_MAX 1024

typedef enum {
    ALZX_PRE_OP_SINGLE,
    ALZX_PRE_OP_ZERO_SHORT,
    ALZX_PRE_OP_ZERO_LONG,
    ALZX_PRE_OP_SAME_RUN
} alzx_pretree_op_kind;

typedef struct alzx_pretree_op {
    alzx_pretree_op_kind kind;
    size_t run;
    alzx_u8 delta;
} alzx_pretree_op;

typedef struct alzx_pretree_ops {
    alzx_pretree_op *items;
    size_t count;
    size_t cap;
} alzx_pretree_ops;

static alzx_pretree_ops *alzx_pretree_ops_new(void)
{
    alzx_pretree_ops *ops;

    ops = (alzx_pretree_ops *)calloc(1, sizeof(alzx_pretree_ops));
    if (!ops) {
        return NULL;
    }
    ops->cap = ALZX_PRETREE_OPS_MAX;
    ops->items = (alzx_pretree_op *)malloc(ops->cap * sizeof(alzx_pretree_op));
    if (!ops->items) {
        free(ops);
        return NULL;
    }
    return ops;
}

static void alzx_pretree_ops_free(alzx_pretree_ops *ops)
{
    if (!ops) {
        return;
    }
    free(ops->items);
    free(ops);
}

/* Mod 17 without signed % — 68000 vbcc calls __lmods for 32-bit modulo. */
static alzx_u8 alzx_mod17(int v)
{
    while (v < 0) {
        v += 17;
    }
    while (v >= 17) {
        v -= 17;
    }
    return (alzx_u8)v;
}

static alzx_u8 alzx_delta_symbol(alzx_u8 prev, alzx_u8 curr)
{
    return alzx_mod17((int)prev - (int)curr);
}

static alzx_u8 alzx_apply_delta(alzx_u8 prev, alzx_u8 sym)
{
    return alzx_mod17((int)prev - (int)sym);
}

static size_t alzx_section_run_threshold(alzx_pretree_section section)
{
    return (section == ALZX_SECTION_LITERAL) ? 4 : 3;
}

static size_t alzx_section_sym17_base(alzx_pretree_section section)
{
    return (section == ALZX_SECTION_LITERAL) ? 4 : 3;
}

static size_t alzx_section_sym18_base(alzx_pretree_section section)
{
    return (section == ALZX_SECTION_LITERAL) ? 20 : 19;
}

static size_t alzx_section_sym19_base(alzx_pretree_section section)
{
    return (section == ALZX_SECTION_LITERAL) ? 4 : 3;
}

static size_t alzx_section_sym17_max(alzx_pretree_section section)
{
    size_t base;

    base = alzx_section_sym17_base(section);
    return base + 15;
}

static size_t alzx_section_sym18_max(alzx_pretree_section section)
{
    size_t base;
    alzx_u32 extra;

    base = alzx_section_sym18_base(section);
    extra = (section == ALZX_SECTION_LITERAL) ? 5u : 6u;
    return base + ((size_t)1 << extra) - 1;
}

static size_t alzx_section_sym19_max(alzx_pretree_section section)
{
    return alzx_section_sym19_base(section) + 1;
}

static alzx_u32 alzx_section_sym17_extra(void)
{
    return 4;
}

static alzx_u32 alzx_section_sym18_extra(alzx_pretree_section section)
{
    return (section == ALZX_SECTION_LITERAL) ? 5u : 6u;
}

static alzx_u32 alzx_section_sym19_extra(void)
{
    return 1;
}

static alzx_status alzx_pretree_ops_push(alzx_pretree_ops *ops, alzx_pretree_op_kind kind)
{
    if (!ops || ops->count >= ops->cap) {
        return ALZX_ERR_BAD_HUFFMAN;
    }
    ops->items[ops->count].kind = kind;
    return ALZX_OK;
}

static alzx_status alzx_pretree_analyse(
    alzx_pretree_section section,
    const alzx_u8 *prev,
    const alzx_u8 *curr,
    size_t count,
    alzx_u32 *freqs,
    alzx_pretree_ops *ops
)
{
    size_t threshold;
    size_t i;
    size_t run_len;
    alzx_u8 cur;
    size_t r;
    alzx_u8 delta;
    alzx_status st;

    memset(freqs, 0, ALZX_PRETREE_SYMBOLS * sizeof(alzx_u32));
    ops->count = 0;
    threshold = alzx_section_run_threshold(section);
    i = 0;
    while (i < count) {
        cur = curr[i];
        run_len = 1;
        while (i + run_len < count && curr[i + run_len] == cur &&
               run_len < alzx_section_sym18_max(section)) {
            run_len++;
        }
        if (run_len >= threshold) {
            if (cur == 0) {
                if (run_len <= alzx_section_sym17_max(section)) {
                    r = run_len;
                    if (r > alzx_section_sym17_max(section)) {
                        r = alzx_section_sym17_max(section);
                    }
                    freqs[17]++;
                    st = alzx_pretree_ops_push(ops, ALZX_PRE_OP_ZERO_SHORT);
                    if (st != ALZX_OK) {
                        return st;
                    }
                    ops->items[ops->count].run = r;
                    ops->count++;
                    i += r;
                    continue;
                } else {
                    r = run_len;
                    if (r > alzx_section_sym18_max(section)) {
                        r = alzx_section_sym18_max(section);
                    }
                    freqs[18]++;
                    st = alzx_pretree_ops_push(ops, ALZX_PRE_OP_ZERO_LONG);
                    if (st != ALZX_OK) {
                        return st;
                    }
                    ops->items[ops->count].run = r;
                    ops->count++;
                    i += r;
                    continue;
                }
            } else {
                r = run_len;
                if (r > alzx_section_sym19_max(section)) {
                    r = alzx_section_sym19_max(section);
                }
                delta = alzx_delta_symbol(prev[i], cur);
                freqs[19]++;
                freqs[delta]++;
                st = alzx_pretree_ops_push(ops, ALZX_PRE_OP_SAME_RUN);
                if (st != ALZX_OK) {
                    return st;
                }
                ops->items[ops->count].run = r;
                ops->items[ops->count].delta = delta;
                ops->count++;
                i += r;
                continue;
            }
        }
        delta = alzx_delta_symbol(prev[i], cur);
        freqs[delta]++;
        st = alzx_pretree_ops_push(ops, ALZX_PRE_OP_SINGLE);
        if (st != ALZX_OK) {
            return st;
        }
        ops->items[ops->count].delta = delta;
        ops->count++;
        i++;
    }
    (void)prev;
    return ALZX_OK;
}

static alzx_status alzx_pretree_emit_ops(
    alzx_bitwriter *writer,
    alzx_pretree_section section,
    const alzx_u8 pretree_lengths[ALZX_PRETREE_SYMBOLS],
    const alzx_u32 reversed[ALZX_PRETREE_SYMBOLS],
    const alzx_pretree_ops *ops
)
{
    size_t i;
    alzx_status st;

    for (i = 0; i < ops->count; i++) {
        switch (ops->items[i].kind) {
        case ALZX_PRE_OP_SINGLE:
            st = alzx_bitwriter_write_bits(writer, reversed[ops->items[i].delta],
                                           pretree_lengths[ops->items[i].delta]);
            break;
        case ALZX_PRE_OP_ZERO_SHORT:
            st = alzx_bitwriter_write_bits(writer, reversed[17], pretree_lengths[17]);
            if (st == ALZX_OK) {
                st = alzx_bitwriter_write_bits(writer,
                    (alzx_u32)(ops->items[i].run - alzx_section_sym17_base(section)),
                    alzx_section_sym17_extra());
            }
            break;
        case ALZX_PRE_OP_ZERO_LONG:
            st = alzx_bitwriter_write_bits(writer, reversed[18], pretree_lengths[18]);
            if (st == ALZX_OK) {
                st = alzx_bitwriter_write_bits(writer,
                    (alzx_u32)(ops->items[i].run - alzx_section_sym18_base(section)),
                    alzx_section_sym18_extra(section));
            }
            break;
        case ALZX_PRE_OP_SAME_RUN:
            st = alzx_bitwriter_write_bits(writer, reversed[19], pretree_lengths[19]);
            if (st == ALZX_OK) {
                st = alzx_bitwriter_write_bits(writer,
                    (alzx_u32)(ops->items[i].run - alzx_section_sym19_base(section)),
                    alzx_section_sym19_extra());
            }
            if (st == ALZX_OK) {
                st = alzx_bitwriter_write_bits(writer, reversed[ops->items[i].delta],
                                               pretree_lengths[ops->items[i].delta]);
            }
            break;
        default:
            st = ALZX_ERR_BAD_HUFFMAN;
            break;
        }
        if (st != ALZX_OK) {
            return st;
        }
    }
    return ALZX_OK;
}

alzx_status alzx_pretree_encode_section(
    alzx_bitwriter *writer,
    alzx_pretree_section section,
    const alzx_u8 *prev,
    const alzx_u8 *curr,
    size_t count
)
{
    alzx_u32 *freqs;
    alzx_u8 *pretree_lengths;
    alzx_u32 *codes;
    alzx_u32 *reversed;
    alzx_pretree_ops *ops;
    size_t i;
    alzx_status st;

    freqs = (alzx_u32 *)calloc(ALZX_PRETREE_SYMBOLS, sizeof(alzx_u32));
    pretree_lengths = (alzx_u8 *)malloc(ALZX_PRETREE_SYMBOLS);
    codes = (alzx_u32 *)malloc(ALZX_PRETREE_SYMBOLS * sizeof(alzx_u32));
    reversed = (alzx_u32 *)malloc(ALZX_PRETREE_SYMBOLS * sizeof(alzx_u32));
    ops = alzx_pretree_ops_new();
    if (!freqs || !pretree_lengths || !codes || !reversed || !ops) {
        free(freqs);
        free(pretree_lengths);
        free(codes);
        free(reversed);
        alzx_pretree_ops_free(ops);
        return ALZX_ERR_NO_MEMORY;
    }

    st = alzx_pretree_analyse(section, prev, curr, count, freqs, ops);
    if (st != ALZX_OK) {
        goto done;
    }
    st = alzx_huffman_build_lengths(freqs, ALZX_PRETREE_SYMBOLS, 15, pretree_lengths);
    if (st != ALZX_OK) {
        goto done;
    }
    alzx_huffman_canonical_codes(pretree_lengths, ALZX_PRETREE_SYMBOLS, codes, reversed);
    for (i = 0; i < ALZX_PRETREE_SYMBOLS; i++) {
        st = alzx_bitwriter_write_bits(writer, pretree_lengths[i], 4);
        if (st != ALZX_OK) {
            goto done;
        }
    }
    st = alzx_pretree_emit_ops(writer, section, pretree_lengths, reversed, ops);

done:
    free(freqs);
    free(pretree_lengths);
    free(codes);
    free(reversed);
    alzx_pretree_ops_free(ops);
    return st;
}

alzx_status alzx_pretree_decode_section(
    alzx_bitreader *reader,
    alzx_pretree_section section,
    alzx_u8 *out,
    size_t count
)
{
    alzx_u8 *pretree_lengths;
    alzx_u16 *pretree_table;
    size_t table_len;
    size_t i;
    alzx_u16 sym;
    alzx_u32 extra;
    size_t run;
    size_t end;
    alzx_u8 new_len;
    alzx_u16 delta_sym;
    alzx_status st;

    pretree_lengths = (alzx_u8 *)malloc(ALZX_PRETREE_SYMBOLS);
    if (!pretree_lengths) {
        return ALZX_ERR_NO_MEMORY;
    }
    for (i = 0; i < ALZX_PRETREE_SYMBOLS; i++) {
        st = alzx_bitreader_read_bits_u8(reader, 4, &pretree_lengths[i]);
        if (st != ALZX_OK) {
            free(pretree_lengths);
            return st;
        }
    }
    st = alzx_huffman_make_decode_table(ALZX_PRETREE_SYMBOLS, 6, pretree_lengths,
                                        &pretree_table, &table_len);
    if (st != ALZX_OK) {
        free(pretree_lengths);
        return st;
    }

    i = 0;
    while (i < count) {
        st = alzx_huffman_decode_symbol(reader, pretree_table, pretree_lengths,
                                        ALZX_PRETREE_SYMBOLS, 6, &sym);
        if (st != ALZX_OK) {
            free(pretree_table);
            free(pretree_lengths);
            return st;
        }
        if (sym <= 16) {
            out[i] = alzx_apply_delta(out[i], (alzx_u8)sym);
            i++;
        } else if (sym == 17) {
            st = alzx_bitreader_read_bits(reader, alzx_section_sym17_extra(), &extra);
            if (st != ALZX_OK) {
                free(pretree_table);
                free(pretree_lengths);
                return st;
            }
            run = alzx_section_sym17_base(section) + extra;
            end = i + run;
            if (end > count) {
                end = count;
            }
            while (i < end) {
                out[i++] = 0;
            }
        } else if (sym == 18) {
            st = alzx_bitreader_read_bits(reader, alzx_section_sym18_extra(section), &extra);
            if (st != ALZX_OK) {
                free(pretree_table);
                free(pretree_lengths);
                return st;
            }
            run = alzx_section_sym18_base(section) + extra;
            end = i + run;
            if (end > count) {
                end = count;
            }
            while (i < end) {
                out[i++] = 0;
            }
        } else if (sym == 19) {
            st = alzx_bitreader_read_bits(reader, alzx_section_sym19_extra(), &extra);
            if (st != ALZX_OK) {
                free(pretree_table);
                free(pretree_lengths);
                return st;
            }
            run = alzx_section_sym19_base(section) + extra;
            st = alzx_huffman_decode_symbol(reader, pretree_table, pretree_lengths,
                                            ALZX_PRETREE_SYMBOLS, 6, &delta_sym);
            if (st != ALZX_OK) {
                free(pretree_table);
                free(pretree_lengths);
                return st;
            }
            if (delta_sym > 16) {
                free(pretree_table);
                free(pretree_lengths);
                return ALZX_ERR_BAD_HUFFMAN;
            }
            new_len = alzx_apply_delta(out[i], (alzx_u8)delta_sym);
            end = i + run;
            if (end > count) {
                end = count;
            }
            while (i < end) {
                out[i++] = new_len;
            }
        } else {
            free(pretree_table);
            free(pretree_lengths);
            return ALZX_ERR_BAD_HUFFMAN;
        }
    }

    free(pretree_table);
    free(pretree_lengths);
    return ALZX_OK;
}
