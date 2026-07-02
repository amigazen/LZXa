/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_buf.c - Growable byte buffer.
 */

#include "alzx_internal.h"

alzx_status alzx_buf_init(alzx_buf *b)
{
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    return ALZX_OK;
}

alzx_status alzx_buf_reserve(alzx_buf *b, size_t need)
{
    alzx_u8 *p;
    size_t new_cap;

    if (need <= b->cap) {
        return ALZX_OK;
    }
    new_cap = b->cap ? b->cap : 64;
    while (new_cap < need) {
        if (new_cap > (size_t)-1 / 2) {
            return ALZX_ERR_NO_MEMORY;
        }
        new_cap *= 2;
    }
    p = (alzx_u8 *)realloc(b->data, new_cap);
    if (!p) {
        return ALZX_ERR_NO_MEMORY;
    }
    b->data = p;
    b->cap = new_cap;
    return ALZX_OK;
}

alzx_status alzx_buf_append(alzx_buf *b, const alzx_u8 *src, size_t n)
{
    alzx_status st;

    if (n == 0) {
        return ALZX_OK;
    }
    st = alzx_buf_reserve(b, b->len + n);
    if (st != ALZX_OK) {
        return st;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return ALZX_OK;
}

alzx_status alzx_buf_push_byte(alzx_buf *b, alzx_u8 v)
{
    return alzx_buf_append(b, &v, 1);
}

void alzx_buf_free(alzx_buf *b)
{
    if (b) {
        free(b->data);
        b->data = NULL;
        b->len = 0;
        b->cap = 0;
    }
}

alzx_level_params alzx_level_params_for(alzx_level level)
{
    alzx_level_params p;

    switch (level) {
    case ALZX_LEVEL_QUICK:
        p.lazy_threshold = 1;
        p.multi_step = 0;
        break;
    case ALZX_LEVEL_MAX:
        p.lazy_threshold = 40;
        p.multi_step = 1;
        break;
    default:
        p.lazy_threshold = 7;
        p.multi_step = 0;
        break;
    }
    return p;
}

alzx_status alzx_latin1_from_utf8(const char *s, alzx_u8 **out, size_t *out_len)
{
    size_t i;
    size_t n;
    alzx_u8 *buf;
    const unsigned char *p;

    if (!s || !out || !out_len) {
        return ALZX_ERR_INVALID_ARG;
    }
    n = strlen(s);
    buf = (alzx_u8 *)malloc(n + 1);
    if (!buf) {
        return ALZX_ERR_NO_MEMORY;
    }
    p = (const unsigned char *)s;
    for (i = 0; i < n; i++) {
        if (p[i] > 0xff) {
            free(buf);
            return ALZX_ERR_FILENAME_NOT_LATIN1;
        }
        buf[i] = (alzx_u8)p[i];
    }
    buf[n] = 0;
    *out = buf;
    *out_len = n;
    return ALZX_OK;
}

alzx_status alzx_utf8_from_latin1(const alzx_u8 *s, size_t s_len, char **out)
{
    char *buf;
    size_t cap;
    size_t i;
    size_t j;
    alzx_u8 b;

    if (!out) {
        return ALZX_ERR_INVALID_ARG;
    }
    cap = s_len * 2 + 1;
    buf = (char *)malloc(cap);
    if (!buf) {
        return ALZX_ERR_NO_MEMORY;
    }
    j = 0;
    for (i = 0; i < s_len; i++) {
        b = s[i];
        if (b < 0x80u) {
            buf[j++] = (char)b;
        } else {
            buf[j++] = (char)(0xc0 | (b >> 6));
            buf[j++] = (char)(0x80 | (b & 0x3fu));
        }
    }
    buf[j] = '\0';
    *out = buf;
    return ALZX_OK;
}
