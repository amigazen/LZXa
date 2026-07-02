/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx.h - Public API for Amiga LZX archive read/write.
 */

#ifndef ALZX_H
#define ALZX_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum alzx_status {
    ALZX_OK = 0,
    ALZX_ERR_IO,
    ALZX_ERR_TRUNCATED,
    ALZX_ERR_INVALID_ARCHIVE,
    ALZX_ERR_CRC_MISMATCH,
    ALZX_ERR_BAD_HUFFMAN,
    ALZX_ERR_FILENAME_TOO_LONG,
    ALZX_ERR_COMMENT_TOO_LONG,
    ALZX_ERR_FILENAME_NOT_LATIN1,
    ALZX_ERR_COMMENT_NOT_LATIN1,
    ALZX_ERR_DATE_OUT_OF_RANGE,
    ALZX_ERR_NO_MEMORY,
    ALZX_ERR_INVALID_ARG
} alzx_status;

typedef enum alzx_level {
    ALZX_LEVEL_QUICK = 1,
    ALZX_LEVEL_NORMAL = 2,
    ALZX_LEVEL_MAX = 3
} alzx_level;

/* Packed LZX date/time (1978..2041). */
typedef struct alzx_datetime {
    unsigned short year;
    unsigned char month;  /* 1..12 */
    unsigned char day;
    unsigned char hour;
    unsigned char minute;
    unsigned char second;
} alzx_datetime;

/* Amiga file attribute byte (PSHAEDWR); default 0x0f (----rwed). */
typedef unsigned char alzx_attrs;

#define ALZX_ATTR_DEFAULT ((alzx_attrs)0x0f)

typedef struct alzx_entry {
    char *filename;
    char *comment;
    alzx_attrs attrs;
    alzx_datetime datetime;
    unsigned char *data;
    size_t data_len;
    size_t packed_len;
    unsigned char pack_mode;
    unsigned long data_crc;
    int data_crc_ok;
    unsigned long data_crc_computed;
} alzx_entry;

typedef struct alzx_writer alzx_writer;
typedef struct alzx_reader alzx_reader;

const char *alzx_status_string(alzx_status st);

/* --- datetime helpers --- */

alzx_status alzx_datetime_pack(const alzx_datetime *dt, unsigned char out[4]);
void alzx_datetime_unpack(const unsigned char in[4], alzx_datetime *dt);
alzx_status alzx_datetime_validate(const alzx_datetime *dt);
void alzx_datetime_from_time_t(alzx_datetime *dt, long t);
int alzx_datetime_compare(const alzx_datetime *a, const alzx_datetime *b);

/* --- writer --- */

alzx_writer *alzx_writer_open(const char *path, alzx_status *err);
/* Open for append when the archive exists, otherwise create a new archive. */
alzx_writer *alzx_writer_open_append(const char *path, alzx_status *err);
alzx_status alzx_writer_add(
    alzx_writer *w,
    const char *filename,
    const char *comment,
    alzx_attrs attrs,
    const alzx_datetime *datetime,
    alzx_level level,
    int store_only,
    const unsigned char *data,
    size_t data_len
);
alzx_status alzx_writer_close(alzx_writer **w);

/* --- reader --- */

alzx_reader *alzx_reader_open(const char *path, alzx_status *err);

typedef void (*alzx_progress_fn)(void *ctx, size_t done, size_t total);
typedef void (*alzx_file_begin_fn)(void *ctx, const char *name, size_t size);
typedef void (*alzx_file_end_fn)(void *ctx, const char *name, int crc_ok,
    unsigned long wanted_crc, unsigned long computed_crc, size_t size);

void alzx_reader_set_progress(
    alzx_reader *r,
    alzx_file_begin_fn on_begin,
    alzx_progress_fn on_progress,
    alzx_file_end_fn on_end,
    void *ctx
);
/*
 * Read the next entry.  Returns ALZX_OK with *entry filled, ALZX_OK with
 * entry->filename == NULL at end-of-archive, or an error code.
 */
alzx_status alzx_reader_next(alzx_reader *r, alzx_entry *entry);
void alzx_reader_close(alzx_reader **r);
void alzx_entry_clear(alzx_entry *entry);

/* --- low-level stream codec (no archive container) --- */

alzx_status alzx_compress(
    const unsigned char *plain,
    size_t plain_len,
    alzx_level level,
    unsigned char **out,
    size_t *out_len
);

alzx_status alzx_decompress(
    const unsigned char *compressed,
    size_t compressed_len,
    size_t expected_len,
    unsigned char **out,
    size_t *out_len
);

/* Enable CRC trace on stderr (also runs the zlib test vector once). */
void alzx_set_crc_debug(int on);

#ifdef __cplusplus
}
#endif

#endif /* ALZX_H */
