/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_bitio.c - 16-bit big-endian LZX bit stream I/O.
 */

#include "alzx_internal.h"

void alzx_bitwriter_init(alzx_bitwriter *w, alzx_buf *out)
{
    w->out = out;
    w->buffer = 0;
    w->bit_count = 0;
}

alzx_status alzx_bitwriter_write_bits(alzx_bitwriter *w, alzx_u32 value, alzx_u32 n)
{
    alzx_u16 word;
    alzx_u8 be[2];

    if (n == 0) {
        return ALZX_OK;
    }
    w->buffer |= (value & ((n >= 32) ? 0xfffffffful : ((1ul << n) - 1ul))) << w->bit_count;
    w->bit_count += n;
    while (w->bit_count >= 16) {
        word = (alzx_u16)(w->buffer & 0xffffu);
        be[0] = (alzx_u8)(word >> 8);
        be[1] = (alzx_u8)(word & 0xffu);
        if (alzx_buf_append(w->out, be, 2) != ALZX_OK) {
            return ALZX_ERR_NO_MEMORY;
        }
        w->buffer >>= 16;
        w->bit_count -= 16;
    }
    return ALZX_OK;
}

alzx_status alzx_bitwriter_flush_word(alzx_bitwriter *w)
{
    if (w->bit_count > 0) {
        return alzx_bitwriter_write_bits(w, 0, 16 - w->bit_count);
    }
    return ALZX_OK;
}

static alzx_status alzx_bitreader_refill(alzx_bitreader *r)
{
    alzx_u8 buf[2];
    long s;
    size_t got;

    if (r->eof) {
        r->shift += 16;
        return ALZX_OK;
    }
    got = 0;
    if (r->pos < r->len) {
        buf[0] = r->data[r->pos++];
        got = 1;
    }
    if (r->pos < r->len) {
        buf[1] = r->data[r->pos++];
        got = 2;
    } else {
        r->eof = 1;
    }
    r->shift += 16;
    s = r->shift;
    if (got >= 1) {
        r->control += ((alzx_u32)buf[0]) << (8 + s);
    }
    if (got >= 2) {
        r->control += ((alzx_u32)buf[1]) << s;
    }
    return ALZX_OK;
}

void alzx_bitreader_init(alzx_bitreader *r, const alzx_u8 *data, size_t len)
{
    r->data = data;
    r->len = len;
    r->pos = 0;
    r->control = 0;
    r->shift = -16;
    r->eof = 0;
}

alzx_status alzx_bitreader_peek_bits(alzx_bitreader *r, alzx_u32 n, alzx_u32 *value)
{
    alzx_u32 mask;

    if (!value) {
        return ALZX_ERR_INVALID_ARG;
    }
    if (n == 0) {
        *value = 0;
        return ALZX_OK;
    }
    while (r->shift < 0) {
        if (alzx_bitreader_refill(r) != ALZX_OK) {
            return ALZX_ERR_TRUNCATED;
        }
    }
    mask = (n >= 32) ? 0xfffffffful : ((1ul << n) - 1ul);
    *value = r->control & mask;
    return ALZX_OK;
}

alzx_status alzx_bitreader_consume_bits(alzx_bitreader *r, alzx_u32 n)
{
    if (n == 0) {
        return ALZX_OK;
    }
    r->control >>= n;
    r->shift -= (long)n;
    if (r->shift < 0) {
        if (alzx_bitreader_refill(r) != ALZX_OK) {
            return ALZX_ERR_TRUNCATED;
        }
    }
    return ALZX_OK;
}

alzx_status alzx_bitreader_read_bits(alzx_bitreader *r, alzx_u32 n, alzx_u32 *value)
{
    alzx_status st;

    st = alzx_bitreader_peek_bits(r, n, value);
    if (st != ALZX_OK) {
        return st;
    }
    return alzx_bitreader_consume_bits(r, n);
}

alzx_status alzx_bitreader_read_bits_u8(alzx_bitreader *r, alzx_u32 n, alzx_u8 *value)
{
    alzx_u32 v;
    alzx_status st;

    st = alzx_bitreader_read_bits(r, n, &v);
    if (st == ALZX_OK && value) {
        *value = (alzx_u8)v;
    }
    return st;
}
