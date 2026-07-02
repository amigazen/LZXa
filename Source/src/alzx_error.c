/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_error.c - Human-readable status strings.
 */

#include "alzx.h"

const char *alzx_status_string(alzx_status st)
{
    switch (st) {
    case ALZX_OK: return "ok";
    case ALZX_ERR_IO: return "i/o error";
    case ALZX_ERR_TRUNCATED: return "truncated input";
    case ALZX_ERR_INVALID_ARCHIVE: return "invalid archive";
    case ALZX_ERR_CRC_MISMATCH: return "crc mismatch";
    case ALZX_ERR_BAD_HUFFMAN: return "malformed huffman tree";
    case ALZX_ERR_FILENAME_TOO_LONG: return "filename too long";
    case ALZX_ERR_COMMENT_TOO_LONG: return "comment too long";
    case ALZX_ERR_FILENAME_NOT_LATIN1: return "filename not ISO-8859-1";
    case ALZX_ERR_COMMENT_NOT_LATIN1: return "comment not ISO-8859-1";
    case ALZX_ERR_DATE_OUT_OF_RANGE: return "date out of range";
    case ALZX_ERR_NO_MEMORY: return "out of memory";
    case ALZX_ERR_INVALID_ARG: return "invalid argument";
    default: return "unknown error";
    }
}
