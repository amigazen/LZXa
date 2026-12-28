/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_huffman.c - Length-limited Huffman build and decode tables.
 */

#include "alzx_internal.h"

#define ALZX_HUFF_MAX_COINS 2048

typedef enum {
    ALZX_NODE_LEAF,
    ALZX_NODE_PAIR
} alzx_node_kind;

typedef struct alzx_huff_node {
    alzx_node_kind kind;
    alzx_u16 sym;
    alzx_u32 left;
    alzx_u32 right;
} alzx_huff_node;

typedef struct alzx_huff_coin {
    alzx_u32 weight;
    alzx_u32 node;
} alzx_huff_coin;

static void alzx_huff_walk_increment(
    const alzx_huff_node *arena,
    alzx_u32 node,
    alzx_u8 *lengths
)
{
    alzx_u32 stack[32];
    int sp;
    alzx_u32 id;

    sp = 0;
    stack[sp++] = node;
    while (sp > 0) {
        id = stack[--sp];
        if (arena[id].kind == ALZX_NODE_LEAF) {
            lengths[arena[id].sym]++;
        } else {
            stack[sp++] = arena[id].left;
            stack[sp++] = arena[id].right;
        }
    }
}

static void alzx_huff_merge_sorted(
    const alzx_huff_coin *a,
    size_t a_len,
    const alzx_huff_coin *b,
    size_t b_len,
    alzx_huff_coin *out,
    size_t *out_len
)
{
    size_t i;
    size_t j;
    size_t k;

    i = 0;
    j = 0;
    k = 0;
    while (i < a_len && j < b_len) {
        if (a[i].weight <= b[j].weight) {
            out[k++] = a[i++];
        } else {
            out[k++] = b[j++];
        }
    }
    while (i < a_len) {
        out[k++] = a[i++];
    }
    while (j < b_len) {
        out[k++] = b[j++];
    }
    *out_len = k;
}

alzx_status alzx_huffman_build_lengths(const alzx_u32 *freqs, size_t n, alzx_u8 max_len, alzx_u8 *lengths)
{
    alzx_huff_node *arena;
    alzx_huff_coin *original;
    alzx_huff_coin *coins;
    alzx_huff_coin *packaged;
    alzx_huff_coin *merged;
    size_t m;
    size_t arena_cap;
    size_t arena_len;
    size_t coin_len;
    size_t merged_len;
    size_t take;
    size_t depth;
    size_t i;
    size_t j;
    size_t pair_idx;

    memset(lengths, 0, n);
    m = 0;
    for (i = 0; i < n; i++) {
        if (freqs[i] > 0) {
            m++;
        }
    }
    if (m == 0) {
        return ALZX_OK;
    }
    if (m == 1) {
        for (i = 0; i < n; i++) {
            if (freqs[i] > 0) {
                lengths[i] = 1;
                if (i == 0 && n > 1) {
                    lengths[1] = 1;
                } else if (i != 0) {
                    lengths[0] = 1;
                }
                return ALZX_OK;
            }
        }
    }

    /*
     * Package-merge creates at most m leaf nodes plus up to m pair nodes for
     * each of (max_len - 1) levels.  Heap, not stack: this can be large.
     */
    arena_cap = m * (size_t)max_len;
    arena = (alzx_huff_node *)malloc(arena_cap * sizeof(alzx_huff_node));
    original = (alzx_huff_coin *)malloc(ALZX_HUFF_MAX_COINS * sizeof(alzx_huff_coin));
    coins = (alzx_huff_coin *)malloc(ALZX_HUFF_MAX_COINS * sizeof(alzx_huff_coin));
    packaged = (alzx_huff_coin *)malloc(ALZX_HUFF_MAX_COINS * sizeof(alzx_huff_coin));
    merged = (alzx_huff_coin *)malloc(ALZX_HUFF_MAX_COINS * sizeof(alzx_huff_coin));
    if (!arena || !original || !coins || !packaged || !merged) {
        free(arena);
        free(original);
        free(coins);
        free(packaged);
        free(merged);
        return ALZX_ERR_NO_MEMORY;
    }

    arena_len = 0;
    for (i = 0; i < n; i++) {
        if (freqs[i] > 0) {
            arena[arena_len].kind = ALZX_NODE_LEAF;
            arena[arena_len].sym = (alzx_u16)i;
            arena_len++;
        }
    }

    j = 0;
    for (i = 0; i < n; i++) {
        if (freqs[i] > 0) {
            original[j].weight = freqs[i];
            original[j].node = (alzx_u32)j;
            j++;
        }
    }
    for (i = 0; i < m; i++) {
        for (j = i + 1; j < m; j++) {
            if (original[j].weight < original[i].weight ||
                (original[j].weight == original[i].weight && original[j].node < original[i].node)) {
                alzx_huff_coin tmp = original[i];
                original[i] = original[j];
                original[j] = tmp;
            }
        }
    }
    coin_len = m;
    memcpy(coins, original, m * sizeof(alzx_huff_coin));

    for (depth = 0; depth < (size_t)max_len - 1; depth++) {
        pair_idx = 0;
        for (i = 0; i + 1 < coin_len; i += 2) {
            if (arena_len >= arena_cap) {
                free(merged);
                free(packaged);
                free(coins);
                free(original);
                free(arena);
                return ALZX_ERR_NO_MEMORY;
            }
            arena[arena_len].kind = ALZX_NODE_PAIR;
            arena[arena_len].left = coins[i].node;
            arena[arena_len].right = coins[i + 1].node;
            packaged[pair_idx].weight = coins[i].weight + coins[i + 1].weight;
            packaged[pair_idx].node = (alzx_u32)arena_len;
            arena_len++;
            pair_idx++;
        }
        alzx_huff_merge_sorted(packaged, pair_idx, original, m, merged, &merged_len);
        coin_len = merged_len;
        memcpy(coins, merged, merged_len * sizeof(alzx_huff_coin));
    }

    take = 2 * m - 2;
    for (i = 0; i < take && i < coin_len; i++) {
        alzx_huff_walk_increment(arena, coins[i].node, lengths);
    }
    free(merged);
    free(packaged);
    free(coins);
    free(original);
    free(arena);
    return ALZX_OK;
}

alzx_u32 alzx_reverse_bits(alzx_u32 value, alzx_u32 n)
{
    alzx_u32 out;
    alzx_u32 v;
    alzx_u32 i;

    out = 0;
    v = value;
    for (i = 0; i < n; i++) {
        out = (out << 1) | (v & 1u);
        v >>= 1;
    }
    return out;
}

void alzx_huffman_canonical_codes(const alzx_u8 *lengths, size_t n, alzx_u32 *codes, alzx_u32 *reversed)
{
    alzx_u32 next_code;
    alzx_u8 length;
    size_t sym;

    memset(codes, 0, n * sizeof(alzx_u32));
    memset(reversed, 0, n * sizeof(alzx_u32));
    next_code = 0;
    for (length = 1; length <= 16; length++) {
        for (sym = 0; sym < n; sym++) {
            if (lengths[sym] == length) {
                codes[sym] = next_code;
                reversed[sym] = alzx_reverse_bits(next_code, length);
                next_code++;
            }
        }
        next_code <<= 1;
    }
}

alzx_status alzx_huffman_make_decode_table(
    size_t number_symbols,
    alzx_u32 table_size,
    const alzx_u8 *lengths,
    alzx_u16 **table_out,
    size_t *table_len_out
)
{
    alzx_u16 *table;
    size_t total;
    alzx_u32 table_mask;
    alzx_u32 pos;
    alzx_u32 bit_mask;
    alzx_u32 bit_num;
    size_t symbol;
    alzx_u32 reverse;
    alzx_u32 leaf;
    alzx_u32 next_symbol_step;
    alzx_u32 next_secondary;
    alzx_u32 pos_shifted;
    alzx_u32 table_mask_shifted;
    alzx_u32 fill;
    alzx_u32 pair;
    size_t i;

    table_mask = 1u << table_size;
    total = (size_t)table_mask + 4 * number_symbols;
    table = (alzx_u16 *)calloc(total, sizeof(alzx_u16));
    if (!table) {
        return ALZX_ERR_NO_MEMORY;
    }

    pos = 0;
    bit_mask = table_mask >> 1;
    for (bit_num = 1; bit_num <= table_size; bit_num++) {
        for (symbol = 0; symbol < number_symbols; symbol++) {
            if ((alzx_u32)lengths[symbol] != bit_num) {
                continue;
            }
            reverse = pos;
            leaf = 0;
            for (i = 0; i < table_size; i++) {
                leaf = (leaf << 1) | (reverse & 1u);
                reverse >>= 1;
            }
            pos += bit_mask;
            if (pos > table_mask) {
                free(table);
                return ALZX_ERR_BAD_HUFFMAN;
            }
            next_symbol_step = 1u << bit_num;
            for (i = 0; i < bit_mask; i++) {
                if (leaf >= total) {
                    free(table);
                    return ALZX_ERR_BAD_HUFFMAN;
                }
                table[leaf] = (alzx_u16)symbol;
                leaf += next_symbol_step;
            }
        }
        bit_mask >>= 1;
    }

    if (pos == table_mask) {
        *table_out = table;
        *table_len_out = total;
        return ALZX_OK;
    }

    for (symbol = pos; symbol < table_mask; symbol++) {
        reverse = symbol;
        leaf = 0;
        for (i = 0; i < table_size; i++) {
            leaf = (leaf << 1) | (reverse & 1u);
            reverse >>= 1;
        }
        table[leaf] = 0;
    }

    next_secondary = table_mask >> 1;
    pos_shifted = pos << 16;
    table_mask_shifted = table_mask << 16;
    bit_mask = 32768u;

    for (bit_num = table_size + 1; bit_num <= 16; bit_num++) {
        for (symbol = 0; symbol < number_symbols; symbol++) {
            if ((alzx_u32)lengths[symbol] != bit_num) {
                continue;
            }
            reverse = pos_shifted >> 16;
            leaf = 0;
            for (i = 0; i < table_size; i++) {
                leaf = (leaf << 1) | (reverse & 1u);
                reverse >>= 1;
            }
            for (fill = 0; fill < bit_num - table_size; fill++) {
                if (table[leaf] == 0) {
                    pair = next_secondary << 1;
                    if (pair + 1 >= total) {
                        free(table);
                        return ALZX_ERR_BAD_HUFFMAN;
                    }
                    table[pair] = 0;
                    table[pair + 1] = 0;
                    table[leaf] = (alzx_u16)next_secondary;
                    next_secondary++;
                }
                leaf = ((alzx_u32)table[leaf]) << 1;
                leaf += (pos_shifted >> (15 - fill)) & 1u;
            }
            table[leaf] = (alzx_u16)symbol;
            pos_shifted += bit_mask;
            if (pos_shifted > table_mask_shifted) {
                free(table);
                return ALZX_ERR_BAD_HUFFMAN;
            }
        }
        bit_mask >>= 1;
    }

    if (pos_shifted != table_mask_shifted) {
        free(table);
        return ALZX_ERR_BAD_HUFFMAN;
    }

    *table_out = table;
    *table_len_out = total;
    return ALZX_OK;
}

alzx_status alzx_huffman_decode_symbol(
    alzx_bitreader *reader,
    const alzx_u16 *table,
    const alzx_u8 *lengths,
    size_t number_symbols,
    alzx_u32 table_size,
    alzx_u16 *symbol_out
)
{
    alzx_u32 root_bits;
    alzx_u16 sym;
    alzx_u32 bit;
    alzx_status st;

    if (!symbol_out) {
        return ALZX_ERR_INVALID_ARG;
    }
    st = alzx_bitreader_peek_bits(reader, table_size, &root_bits);
    if (st != ALZX_OK) {
        return st;
    }
    sym = table[root_bits];
    if ((size_t)sym < number_symbols) {
        st = alzx_bitreader_consume_bits(reader, lengths[sym]);
        if (st != ALZX_OK) {
            return st;
        }
        *symbol_out = sym;
        return ALZX_OK;
    }

    st = alzx_bitreader_consume_bits(reader, table_size);
    if (st != ALZX_OK) {
        return st;
    }
    while ((size_t)sym >= number_symbols) {
        st = alzx_bitreader_read_bits(reader, 1, &bit);
        if (st != ALZX_OK) {
            return st;
        }
        sym = table[((alzx_u32)sym << 1) | bit];
    }
    *symbol_out = sym;
    return ALZX_OK;
}
