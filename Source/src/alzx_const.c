/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_const.c - LZX format constants and slot lookup tables.
 *
 * Tables live in writable DATA, not CONST — vbcc/vlink may serve rodata
 * incorrectly on some 68k link setups (same issue as alzx_crc32_table).
 */

#include "alzx_internal.h"

alzx_u8 alzx_table_one[32] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14
};

alzx_u32 alzx_table_two[32] = {
    0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192,
    256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096, 6144,
    8192, 12288, 16384, 24576, 32768, 49152
};

alzx_u32 alzx_table_three[16] = {
    0, 1, 3, 7, 15, 31, 63, 127, 255, 511, 1023, 2047,
    4095, 8191, 16383, 32767
};

void alzx_build_slot_lookup(alzx_u8 table[ALZX_SLOT_LOOKUP_LEN])
{
    size_t slot;
    size_t base;
    size_t width;
    size_t end;
    size_t i;

    memset(table, 0, ALZX_SLOT_LOOKUP_LEN);
    table[0] = 0;
    table[1] = 1;
    table[2] = 2;
    table[3] = 3;
    for (slot = 4; slot < 32; slot++) {
        base = (size_t)alzx_table_two[slot];
        width = (size_t)1 << alzx_table_one[slot];
        if (base >= ALZX_SLOT_LOOKUP_LEN) {
            break;
        }
        end = base + width;
        if (end > ALZX_SLOT_LOOKUP_LEN) {
            end = ALZX_SLOT_LOOKUP_LEN;
        }
        for (i = base; i < end; i++) {
            table[i] = (alzx_u8)slot;
        }
    }
}

alzx_u8 alzx_position_slot(const alzx_u8 table[ALZX_SLOT_LOOKUP_LEN], alzx_u32 pos)
{
    if (pos < 0x200u) {
        return table[pos];
    }
    return (alzx_u8)(table[pos >> 8] + 16);
}

alzx_u8 alzx_length_slot(const alzx_u8 table[ALZX_SLOT_LOOKUP_LEN], size_t raw_len)
{
    size_t idx;

    idx = raw_len - ALZX_MIN_MATCH;
    return table[idx];
}
